#!/usr/bin/env python3
"""
p4-port — Zero-modification M-VAVE FM-1 firmware porting CLI for P4-1 Synth.

Takes ANY unmodified M-VAVE FM-1 firmware repository (SLOOP 3, SLOOP v1/v2,
Felucca, X0X, Melodee, fm1_open, etc.), auto-detects its adapter family,
generates an out-of-tree ESP-IDF project under .p4-port-build/ (leaving the
upstream repository 100% untouched), cross-compiles to ESP32-P4 RISC-V, and
optionally flashes directly to the Waveshare ESP32-P4-WIFI6-DEV-KIT.
"""

import argparse
import glob
import json
import os
import pathlib
import re
import shutil
import subprocess
import sys
import time
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
BUILD_ROOT = ROOT / ".p4-port-build"
DIST = ROOT / "dist"

ADAPTER_SIGNATURES = [
    ("fm1-base", ["app/fm1.toml"]),
    ("sloop3-hal", ["hal/fm1/board.h", "fw/main.c"]),
    ("felucca-bsp", ["firmware/hal/fm1_lcd_hw.h", "boards/fm1/fm1_lcd.h", "firmware/src/felucca.c"]),
    ("fm1-open", ["sdk/include/fm1_engine_control.h", "app/board"]),
]

ADAPTER_TIERS = {
    "fm1-base":    ("Level 2", "Portable Host",      "Native C/C++ via portable FM-1 TOML host API"),
    "sloop3-hal":  ("Level 2", "Portable Host",      "Native C/C++ via SLOOP 3 hal/fm1/ portable host API"),
    "felucca-bsp": ("Level 1", "BSP Shim",           "Native C99 via pure-C99 fm1_*.h JieLi BSP shims"),
    "fm1-open":    ("Level 1", "BSP Shim",           "Native C/C++ via M-VAVE fm1_engine_control.h bridge"),
    "wasm-vibe":   ("Level 3", "WAMR AOT Catch-All", "Universal WebAssembly Flash-XIP AOT host (.wasm / .aot / Hub)"),
}


def format_adapter_tier(adapter: str) -> str:
    info = ADAPTER_TIERS.get(adapter)
    if not info:
        return "Unknown (no Level 1 or Level 2 signature matched)"
    return f"{info[0]} ({info[1]})"


def prompt_level3_fallback(app_name: str, reason: str) -> bool:
    """Ask the user interactively if they want to fall back to Level 3 (WAMR)."""
    print(f"\n[p4-port] {reason}")
    print("  Level 1 (BSP Shim) and Level 2 (Portable Host) are not available for this target.")
    print("  Level 3 (WAMR) runs the universal WebAssembly (.wasm/.aot) build on ESP32-P4 via")
    print("  Flash-XIP AOT (slightly higher CPU overhead than native Level 1/2 ports).")
    if not sys.stdin.isatty():
        print("  Non-interactive session detected: pass --allow-wasm (or --adapter wasm-vibe) to opt in.")
        return False
    try:
        ans = input(f"  Proceed with Level 3 (WAMR) fallback for '{app_name}'? [y/N]: ").strip().lower()
    except (EOFError, KeyboardInterrupt):
        print()
        return False
    return ans in ("y", "yes")


def find_idf_activate_script() -> str | None:
    if os.environ.get("IDF_ACTIVATE_SCRIPT"):
        return os.environ["IDF_ACTIVATE_SCRIPT"]
    if os.environ.get("IDF_PATH") and shutil.which("idf.py"):
        return None
    candidates = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/activate_idf_*.sh")))
    return candidates[-1] if candidates else None


def detect_adapter(repo_dir: pathlib.Path) -> str:
    for adapter, markers in ADAPTER_SIGNATURES:
        for marker in markers:
            if (repo_dir / marker).exists():
                return adapter
    return "unknown"


def resolve_source(source: str) -> pathlib.Path:
    p = pathlib.Path(source)
    if p.exists():
        return p.resolve()
    if source.startswith("http://") or source.startswith("https://") or source.endswith(".git"):
        name = source.rstrip("/").split("/")[-1].removesuffix(".git")
        dest = BUILD_ROOT / "upstream" / name
        if not dest.exists():
            dest.parent.mkdir(parents=True, exist_ok=True)
            subprocess.run(["git", "clone", "--depth", "1", source, str(dest)], check=True)
        return dest.resolve()
    print(f"Error: source not found: {source}", file=sys.stderr)
    sys.exit(1)


def discover_custom_sections(scan_dirs: list[pathlib.Path]) -> tuple[list[str], list[str]]:
    """Scan upstream C/H sources for __attribute__((section(...))) so ESP-IDF ldgen
    automatically places any JieLi custom sections with zero manual .lf maintenance."""
    sec_re = re.compile(r'section\s*\(\s*"([^"]+)"\s*\)')
    std_prefixes = (".text", ".rodata", ".data", ".bss", ".noinit", ".iram", ".iram0", ".dram", ".dram0", ".flash", ".rtc", ".init", ".fini")
    text_secs: set[str] = set()
    bss_secs: set[str] = set()

    for d in scan_dirs:
        if not d.exists():
            continue
        for f in d.rglob("*"):
            if f.suffix not in (".c", ".h"):
                continue
            try:
                content = f.read_text(encoding="utf-8", errors="ignore")
            except OSError:
                continue
            for m in sec_re.finditer(content):
                sec = m.group(1).strip()
                if not sec or not re.fullmatch(r"[A-Za-z0-9_.\-]+", sec):
                    continue
                if any(sec == p or sec.startswith(p + ".") for p in std_prefixes):
                    continue
                low = sec.lower()
                if any(k in low for k in ("text", "xt", "code", "rodata", "hot", "fast", "isr")):
                    text_secs.add(sec)
                else:
                    bss_secs.add(sec)

    return sorted(text_secs), sorted(bss_secs)


def write_auto_lf(lf_path: pathlib.Path, mapping_name: str, scan_dirs: list[pathlib.Path],
                  extra_text: list[str] | None = None, extra_bss: list[str] | None = None) -> None:
    text_secs, bss_secs = discover_custom_sections(scan_dirs)
    text_set = sorted(set(text_secs) | set(extra_text or []))
    bss_set = sorted(set(bss_secs) | set(extra_bss or []))

    lines = []
    scheme_entries = []
    if text_set:
        lines.append("[sections:fm1_auto_text]\nentries:")
        for s in text_set:
            lines.append(f"    {s}+")
        lines.append("")
        scheme_entries.append("    fm1_auto_text -> flash_text")
    if bss_set:
        lines.append("[sections:fm1_auto_bss]\nentries:")
        for s in bss_set:
            lines.append(f"    {s}+")
        lines.append("")
        # Place large FM-1 custom BSS pools (.pool/.ramx/.lowram/.lowbuf/.lowbss) in 32 MB PSRAM
        # so internal DMA SRAM stays wide open for USB-MIDI Host and 4-bit SDIO!
        scheme_entries.append("    fm1_auto_bss -> extern_ram")

    if not scheme_entries:
        lf_path.write_text("# No custom upstream sections detected\n", encoding="utf-8")
        return

    lines.append("[scheme:fm1_auto_default]\nentries:")
    lines.extend(scheme_entries)
    lines.append(f"\n[mapping:{mapping_name}]\narchive: libmain.a\nentries:\n    * (fm1_auto_default)\n")
    lf_path.write_text("\n".join(lines), encoding="utf-8")
    print(f"p4-port v2 auto-ldgen: {len(text_set)} code sections, {len(bss_set)} data/bss sections -> {lf_path.name}")


def run_upstream_generators(repo_dir: pathlib.Path, gen_dir: pathlib.Path, gen_py: str) -> None:
    """Dynamically execute upstream tools/build.py:generate() into out-of-tree gen_dir
    (zero upstream edits, zero hardcoded generator tables!). Falls back to known scripts."""
    build_py = repo_dir / "tools" / "build.py"
    gen_env = os.environ.copy()
    py_paths = [str(repo_dir / "tools"), str(repo_dir / "firmware" / "engines"), str(repo_dir)]
    if gen_env.get("PYTHONPATH"):
        py_paths.append(gen_env["PYTHONPATH"])
    gen_env["PYTHONPATH"] = os.pathsep.join(py_paths)

    if build_py.exists() and not any(gen_dir.glob("*.h")):
        runner = (
            "import importlib.util, pathlib, sys\n"
            f"bp = pathlib.Path({str(build_py)!r})\n"
            "spec = importlib.util.spec_from_file_location('upstream_build', bp)\n"
            "mod = importlib.util.module_from_spec(spec)\n"
            "spec.loader.exec_module(mod)\n"
            "if hasattr(mod, 'generate'):\n"
            f"    mod.GEN = pathlib.Path({str(gen_dir)!r})\n"
            f"    mod.OUT = pathlib.Path({str(gen_dir.parent)!r})\n"
            "    mod.generate()\n"
            "    sys.exit(0)\n"
            "sys.exit(2)\n"
        )
        res = subprocess.run([gen_py, "-c", runner], cwd=str(repo_dir), env=gen_env, check=False)
        if res.returncode == 0 and any(gen_dir.glob("*.h")):
            print(f"p4-port v2: dynamically ran upstream tools/build.py:generate() -> {gen_dir}")

    # Copy any headers generated into upstream build/gen or firmware/gen by build.py
    for extra_gen in (repo_dir / "build" / "gen", repo_dir / "firmware" / "gen"):
        if extra_gen.exists():
            for hf in extra_gen.glob("*.h"):
                dst = gen_dir / hf.name
                if not dst.exists():
                    shutil.copy2(hf, dst)

    # Fallback / top-up for any missing generated headers (e.g. gen_tables.py -> felucca_tables.h)
    tools_dir = repo_dir / "tools"
    gen_cmds = [
        ("gen_font.py",       [str(gen_dir / "felucca_font.h")],    gen_dir / "felucca_font.h"),
        ("gen_icons.py",      [str(gen_dir / "felucca_icons.h")],   gen_dir / "felucca_icons.h"),
        ("gen_samples.py",    [str(gen_dir / "felucca_samples.h")], gen_dir / "felucca_samples.h"),
        ("gen_drumkits.py",   [str(gen_dir / "felucca_drumkits.h")],gen_dir / "felucca_drumkits.h"),
        ("gen_logo.py",       [str(gen_dir / "sloop_logo.h")],      gen_dir / "sloop_logo.h"),
        ("gen_tables.py",     [str(gen_dir / "felucca_tables.h")],  gen_dir / "felucca_tables.h"),
        ("gen_fm6_patches.py",[str(gen_dir / "felucca_fm6.h")],     gen_dir / "felucca_fm6.h"),
    ]
    for script_name, extra_args, sentinel in gen_cmds:
        sp = tools_dir / script_name
        if sp.exists() and not sentinel.exists():
            subprocess.run([gen_py, str(sp), *extra_args], cwd=str(repo_dir), env=gen_env, check=False)
            if not sentinel.exists():
                subprocess.run([gen_py, str(sp)], cwd=str(repo_dir), env=gen_env, check=False)
                for found in repo_dir.rglob(sentinel.name):
                    if found != sentinel:
                        shutil.copy2(found, sentinel)
                        break


def collect_sloop3_sources(repo_dir: pathlib.Path) -> list[pathlib.Path]:
    """Collect unmodified upstream SLOOP 3 / HAL-family C sources (excluding JieLi hal/fm1/*.c)."""
    srcs = []
    for sub in ("engine", "seq", "app"):
        d = repo_dir / sub
        if d.exists():
            srcs.extend(sorted(d.glob("*.c")))
    fw_main = repo_dir / "fw" / "main.c"
    if fw_main.exists():
        srcs.append(fw_main)
    return srcs


def generate_sloop3_project(repo_dir: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    main_dir = proj_dir / "main"
    main_dir.mkdir(parents=True, exist_ok=True)

    upstream_srcs = collect_sloop3_sources(repo_dir)
    adapter_src = ROOT / "sdk" / "layer2-fm1" / "adapters" / "sloop3-hal" / "sloop3_hal_p4.c"

    # Root CMakeLists.txt
    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    # Copy partition table & sdkconfig.defaults from p4-base
    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    shutil.copy2(ROOT / "firmware" / "p4-base" / "sdkconfig.defaults", proj_dir / "sdkconfig.defaults")

    # Generated ESP-IDF entry point wrapping unmodified upstream fw/main.c (renamed via -Dapp_main=fm1_target_main)
    (main_dir / "p4_port_entry.c").write_text(f"""#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "p4synth_fm1/fm1_virt.h"

extern int fm1_target_main(uint32_t arg);

static void fm1_app_task(void *arg)
{{
    (void)arg;
    fm1_target_main(0);
    vTaskDelete(NULL);
}}

void app_main(void)
{{
    ESP_LOGI("p4_port", "=== P4-1 Synth Layer 2: Running unmodified '{app_name}' (sloop3-hal) ===");
    ESP_ERROR_CHECK(fm1_virt_init(FM1_ADAPTER_SLOOP3_HAL, "{app_name}"));
    /* Run unmodified FM-1 firmware in a generous 32 KB stack task on Core 0
     * while Core 1 runs hard-real-time ES8311 DMA audio! */
    xTaskCreatePinnedToCore(fm1_app_task, "fm1_app", 32768, NULL, 5, NULL, 0);
}}
""", encoding="utf-8")

    src_lines = ['        "p4_port_entry.c"', f'        "{adapter_src}"']
    for s in upstream_srcs:
        src_lines.append(f'        "{s}"')

    # Auto-discover all upstream JieLi custom sections (zero manual .lf maintenance!)
    write_auto_lf(
        main_dir / "p4_sloop3.lf",
        "p4_sloop3_sections",
        [repo_dir / "engine", repo_dir / "seq", repo_dir / "app", repo_dir / "fw", repo_dir / "core"],
        extra_text=["tw_xt", ".xtext.seq"],
        extra_bss=[".lowbss", "twlow", ".bootbss"],
    )

    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
{chr(10).join(src_lines)}
    INCLUDE_DIRS
        "."
        "{ROOT / 'sdk' / 'layer2-fm1' / 'adapters' / 'sloop3-hal' / 'include'}"
        "{repo_dir}"
        "{repo_dir / 'hal' / 'fm1'}"
        "{repo_dir / 'engine'}"
        "{repo_dir / 'seq'}"
        "{repo_dir / 'app'}"
        "{repo_dir / 'core'}"
    LDFRAGMENTS
        "p4_sloop3.lf"
    REQUIRES
        layer1
        layer2-fm1
)

# Apply -DHOST and rename upstream app_main ONLY on upstream files (zero upstream edits!)
set_source_files_properties(
    "{repo_dir / 'fw' / 'main.c'}"
    PROPERTIES COMPILE_OPTIONS "-DHOST;-Dapp_main=fm1_target_main;-include;p4_sloop3_compat.h;-Wno-error;-w"
)
foreach(_src {' '.join(f'"{s}"' for s in upstream_srcs if s.name != 'main.c')})
    set_source_files_properties(
        "${{_src}}"
        PROPERTIES COMPILE_OPTIONS "-DHOST;-Wno-error;-w"
    )
endforeach()
""", encoding="utf-8")


def generate_felucca_project(repo_dir: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    main_dir = proj_dir / "main"
    gen_dir = proj_dir / "gen"
    virt_dir = proj_dir / "virt"
    main_dir.mkdir(parents=True, exist_ok=True)
    gen_dir.mkdir(parents=True, exist_ok=True)
    virt_dir.mkdir(parents=True, exist_ok=True)

    # Initialize any git submodules (e.g. firmware/engines Felucca-Engines in fmini-1)
    if (repo_dir / ".gitmodules").exists():
        subprocess.run(["git", "submodule", "update", "--init", "--depth", "1"],
                       cwd=str(repo_dir), check=False)

    # Dynamically invoke upstream tools/build.py:generate() out-of-tree (zero upstream edits!)
    venv_pythons = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/python/*/venv/bin/python")))
    gen_py = venv_pythons[-1] if venv_pythons else sys.executable
    run_upstream_generators(repo_dir, gen_dir, gen_py)

    # Real virt/src directory with per-file symlinks so relative #include "../hal/fm1_*.h"
    # resolves to virt/hal (our P4 Layer 2 headers) rather than upstream/firmware/hal!
    src_link = virt_dir / "src"
    hal_link = virt_dir / "hal"
    if src_link.is_symlink():
        src_link.unlink()
    elif src_link.exists():
        shutil.rmtree(src_link)
    src_link.mkdir(parents=True, exist_ok=True)
    for item in (repo_dir / "firmware" / "src").iterdir():
        (src_link / item.name).symlink_to(item)
    if hal_link.is_symlink() or hal_link.exists():
        hal_link.unlink()
    hal_link.symlink_to(ROOT / "sdk" / "layer2-fm1" / "adapters" / "felucca-bsp" / "include")
    # Also symlink any sibling firmware/ subdirs (e.g. engines/, assets/) so ../engines/... resolves
    for sib in (repo_dir / "firmware").iterdir():
        if sib.is_dir() and sib.name not in ("src", "hal"):
            sib_link = virt_dir / sib.name
            if sib_link.is_symlink() or sib_link.exists():
                sib_link.unlink()
            sib_link.symlink_to(sib)

    # Auto-discover unity entry .c file in firmware/src/:
    # 1. Prefer a unity wrapper that #includes "main.c" (e.g. tonitor.c, felucca.c)
    unit_src = None
    for cf in sorted(src_link.glob("*.c")):
        if cf.name == "main.c":
            continue
        try:
            txt = cf.read_text(encoding="utf-8", errors="ignore")
            if re.search(r'#\s*include\s*"main\.c"', txt):
                unit_src = cf
                break
        except OSError:
            continue
    # 2. Otherwise prefer felucca.c / main.c / whichever defines fm1_main()
    if unit_src is None:
        for cand in ("felucca.c", "main.c"):
            if (src_link / cand).exists():
                unit_src = src_link / cand
                break
    if unit_src is None:
        for cf in sorted(src_link.glob("*.c")):
            try:
                if "fm1_main(" in cf.read_text(encoding="utf-8", errors="ignore"):
                    unit_src = cf
                    break
            except OSError:
                continue
    if unit_src is None:
        unit_src = src_link / "main.c"

    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    shutil.copy2(ROOT / "firmware" / "p4-base" / "sdkconfig.defaults", proj_dir / "sdkconfig.defaults")

    (main_dir / "p4_port_entry.c").write_text(f"""#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "p4synth_fm1/fm1_virt.h"

extern void fm1_p4_run(void);

static void fm1_app_task(void *arg)
{{
    (void)arg;
    fm1_p4_run();
    vTaskDelete(NULL);
}}

void app_main(void)
{{
    ESP_LOGI("p4_port", "=== P4-1 Synth Layer 2: Running unmodified '{app_name}' (felucca-bsp) ===");
    ESP_ERROR_CHECK(fm1_virt_init(FM1_ADAPTER_FELUCCA_BSP, "{app_name}"));
    xTaskCreatePinnedToCore(fm1_app_task, "fm1_app", 16384, NULL, 5, NULL, 0);
}}
""", encoding="utf-8")

    (main_dir / "felucca_p4_wrap.c").write_text(f"""/* Out-of-tree wrapper for unmodified {app_name} (zero upstream edits) */
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#define memcpy  felucca_memcpy
#define memcmp  felucca_memcmp
#define memset  felucca_memset
#include "{unit_src.name}"

void fm1_p4_run(void)
{{
    fm1_main();
}}
""", encoding="utf-8")

    write_auto_lf(
        main_dir / "p4_felucca.lf",
        "p4_felucca_sections",
        [repo_dir / "firmware" / "src", gen_dir],
        extra_text=[".rt_text", ".ram_text", ".c1_text", ".hot_text"],
        extra_bss=[".lowram", ".lowbuf", ".pool"],
    )

    # Discover any separate engine .c translation units (e.g. firmware/src/engine/engine.c)
    # that are NOT #included by the unity file
    extra_felucca_srcs = []
    unit_txt = ""
    try:
        for cf in (repo_dir / "firmware" / "src").rglob("*.c"):
            if cf.parent == (repo_dir / "firmware" / "src") or cf.parent.name == "app":
                unit_txt += cf.read_text(encoding="utf-8", errors="ignore") + "\n"
    except OSError:
        pass
    for eng_dir in (
        repo_dir / "firmware" / "src" / "engine",
        repo_dir / "firmware" / "src" / "dsp",
        repo_dir / "firmware" / "engine",
    ):
        if eng_dir.exists():
            for ef in sorted(eng_dir.glob("*.c")):
                if ef.name not in unit_txt:
                    extra_felucca_srcs.append(ef)

    felucca_srcs = [
        '        "p4_port_entry.c"',
        '        "felucca_p4_wrap.c"',
        f'        "{ROOT / "sdk" / "layer2-fm1" / "adapters" / "felucca-bsp" / "felucca_bsp_p4.c"}"',
        *[f'        "{s}"' for s in extra_felucca_srcs],
    ]
    felucca_props_files = ['"felucca_p4_wrap.c"'] + [f'"{s}"' for s in extra_felucca_srcs]

    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
{chr(10).join(felucca_srcs)}
    INCLUDE_DIRS
        "."
        "{ROOT / 'sdk' / 'layer2-fm1' / 'adapters' / 'felucca-bsp'}"
        "{hal_link}"
        "{gen_dir}"
        "{src_link}"
    LDFRAGMENTS
        "p4_felucca.lf"
    REQUIRES
        layer1
        layer2-fm1
)

set_source_files_properties(
    {' '.join(felucca_props_files)}
    PROPERTIES COMPILE_OPTIONS "-DFELUCCA_CPU1=0;-DFELUCCA_DUAL_CORE=0;-DFELUCCA_HOTRAM=0;-DFELUCCA_OTA=0;-DFELUCCA_UAC=0;-DFELUCCA_UART=0;-DFELUCCA_CDC=0;-DFELUCCA_BLE=0;-DMELODEE_CACHE_RAM=0;-DX0X_DEBUG=0;-DOM_BUILD_ID=1u;-Wno-error;-w"
)
""", encoding="utf-8")


def generate_fm1_base_project(repo_dir: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    """Future-proof portable adapter for ANY charlesvestal/fm1-base synth (LOOM-8, AMB-1, etc.).
    Compiles the upstream repo's OWN base/host/plat_host.c (-DPLAT_HOST=1 -DPLAT_WEB=1) directly
    onto ESP32-P4 RISC-V — zero hand-written JieLi HAL shims to chase!"""
    import tomllib

    main_dir = proj_dir / "main"
    main_dir.mkdir(parents=True, exist_ok=True)

    base_dir = repo_dir / "base"
    if not (base_dir / "host" / "plat_host.c").exists():
        print(f"p4-port: initializing fm1-base submodule in {repo_dir} ...")
        subprocess.run(["git", "submodule", "update", "--init", "--depth", "1", "base"],
                       cwd=str(repo_dir), check=True)

    app_dir = repo_dir / "app"
    conf = tomllib.loads((app_dir / "fm1.toml").read_text(encoding="utf-8"))

    # Run upstream base/tools/build.py --host once to trigger all upstream header generators
    # (fm1b_conf.h, felucca_font.h, ann_words.h, fm1_res_data.h, etc.) into app/build/gen/
    gen_dir = app_dir / "build" / "gen"
    if not gen_dir.exists() or not any(gen_dir.glob("*.h")):
        venv_pythons = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/python/*/venv/bin/python")))
        py_bin = sys.executable
        for cand in [sys.executable, *venv_pythons]:
            if subprocess.run([cand, "-c", "import PIL"], capture_output=True).returncode == 0:
                py_bin = cand
                break
        subprocess.run([py_bin, str(base_dir / "tools" / "build.py"), str(app_dir), "--host"],
                       cwd=str(repo_dir), check=False)

    # Collect optional o2 C/C++ files listed in app/fm1.toml (supports globs like "../core/*.c"!)
    o2_srcs = []
    for rel in conf.get("o2", []):
        pattern = str((app_dir / rel).resolve())
        matches = sorted(glob.glob(pattern))
        for m in matches:
            mp = pathlib.Path(m)
            if mp.is_file() and mp not in o2_srcs:
                o2_srcs.append(mp)
        if not matches:
            p = (app_dir / rel).resolve()
            if p.is_file() and p not in o2_srcs:
                o2_srcs.append(p)

    extra_incs = [str(app_dir / d) for d in conf.get("include", []) if (app_dir / d).exists()]
    inc_dirs = [
        ".",
        str(base_dir / "device"),
        str(base_dir / "include"),
        str(base_dir / "lib"),
        str(base_dir / "host"),
        str(app_dir),
        str(gen_dir),
        *extra_incs,
    ]

    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    shutil.copy2(ROOT / "firmware" / "p4-base" / "sdkconfig.defaults", proj_dir / "sdkconfig.defaults")

    # Bridge upstream base/host/plat_host.c (PLAT_WEB=1) straight into Layer 2 fm1_virt!
    (main_dir / "fm1_base_p4_wrap.c").write_text(f"""/* Portable Layer 2 bridge for unmodified fm1-base synth '{app_name}' */
#define PLAT_HOST 1
#define PLAT_WEB  1
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "p4synth_fm1/fm1_virt.h"

static void web_said(const uint8_t *p, uint32_t n) {{ (void)p; (void)n; }}
static void web_audio(const int32_t *blk, uint32_t n) {{ (void)blk; (void)n; }}

#include "plat_host.c"

static EXT_RAM_BSS_ATTR int32_t s_p4_blk[2u * APP_BLOCK];

static void fm1_base_app_task(void *arg)
{{
    (void)arg;
    master = 3200u;
    boot();
    uint32_t last_frame_ms = 0;
    uint32_t last_ms = (uint32_t)(esp_timer_get_time() / 1000LL);

    while (1) {{
        uint32_t cur_ms = (uint32_t)(esp_timer_get_time() / 1000LL);
        /* 1. Feed live panel & MIDI inputs from Layer 2 fm1_virt */
        held_btn = fm1_virt_buttons();
        held_keys = fm1_virt_keys();
        for (int e = 0; e < 7; e++) {{
            int d = fm1_virt_enc_take(e);
            if (d) enc_acc[e] += d;
        }}
        uint8_t pkt[4];
        while (fm1_virt_usb_midi_take(pkt)) {{
            if (mi_w - mi_r < MQ) {{
                uint32_t w = (uint32_t)pkt[0] | ((uint32_t)pkt[1] << 8) |
                             ((uint32_t)pkt[2] << 16) | ((uint32_t)pkt[3] << 24);
                min_q[mi_w % MQ] = w & ~0xF0u;
                min_port[mi_w++ % MQ] = PORT_USB;
            }}
        }}

        /* 2. Advance simulation ms & render UI frame (~30 FPS) */
        uint32_t dt = cur_ms - last_ms;
        if (dt > 20u) dt = 20u;
        if (dt == 0u) dt = 1u;
        last_ms = cur_ms;
        sim_ms_begin(dt);
        bool do_draw = ((cur_ms - last_frame_ms) >= 33u);
        sim_ms_end(do_draw ? 1 : 0);
        if (do_draw) {{
            last_frame_ms = cur_ms;
            fm1_virt_lcd_blit_be(0, 0, 240, 240, (const uint8_t *)fb);
            fm1_virt_lcd_flush();
        }}

        /* 3. Keep 44.1 kHz Layer 2 audio ring fed */
        int renders = 0;
        while (fm1_virt_audio_free_frames() >= APP_BLOCK && renders < 4) {{
            sim_render(s_p4_blk);
            fm1_virt_audio_submit_q23(s_p4_blk, APP_BLOCK);
            renders++;
        }}

        vTaskDelay(pdMS_TO_TICKS(2));
    }}
}}

void app_main(void)
{{
    ESP_LOGI("p4_port", "=== P4-1 Synth Layer 2: Running unmodified '{app_name}' (fm1-base portable host) ===");
    ESP_ERROR_CHECK(fm1_virt_init(FM1_ADAPTER_FM1_BASE, "{app_name}"));
    xTaskCreatePinnedToCore(fm1_base_app_task, "fm1_base", 32768, NULL, 5, NULL, 0);
}}
""", encoding="utf-8")

    # On 32-bit RISC-V newlib, uint32_t is 'unsigned long' (not 'unsigned int'), so C++
    # files that take 'unsigned &' and pass 'uint32_t' fail to bind. Stage an out-of-tree
    # copy in main/ with 'unsigned &' -> 'uint32_t &' (zero upstream repo edits!).
    resolved_o2 = []
    for s in o2_srcs:
        if s.suffix.lower() in (".cpp", ".cc", ".cxx"):
            txt = s.read_text(encoding="utf-8", errors="ignore")
            if re.search(r"static\s+(?:inline\s+)?\w+\s+\w+\s*\(\s*unsigned\s*&", txt):
                patched = re.sub(
                    r"(static\s+(?:inline\s+)?\w+\s+\w+\s*)\(\s*unsigned\s*&\s*(\w+)\s*\)",
                    r"template<typename _P4U32> \1(_P4U32 &\2)",
                    txt,
                )
                dst = main_dir / s.name
                dst.write_text(patched, encoding="utf-8")
                resolved_o2.append(dst)
                extra_incs.append(str(s.parent))
                continue
        resolved_o2.append(s)
    o2_srcs = resolved_o2
    inc_dirs = [
        ".",
        str(base_dir / "device"),
        str(base_dir / "include"),
        str(base_dir / "lib"),
        str(base_dir / "host"),
        str(app_dir),
        str(gen_dir),
        *extra_incs,
    ]

    src_lines = ['        "fm1_base_p4_wrap.c"'] + [f'        "{s}"' for s in o2_srcs]
    inc_lines = [f'        "{d}"' for d in inc_dirs]

    # Place all fm1-base simulator + app .bss AND any custom JieLi sections (.pool, .lowram, etc.) in 32 MB PSRAM!
    text_secs, bss_secs = discover_custom_sections([repo_dir / "app", repo_dir / "core", repo_dir / "base"])
    bss_set = sorted(set(bss_secs) | {".pool", ".lowram", ".lowbuf", ".ramx"})
    lf_lines = []
    scheme_entries = ["    bss -> extern_ram"]
    if text_secs:
        lf_lines.append("[sections:fm1b_auto_text]\nentries:")
        lf_lines.extend(f"    {s}+" for s in text_secs)
        lf_lines.append("")
        scheme_entries.append("    fm1b_auto_text -> flash_text")
    if bss_set:
        lf_lines.append("[sections:fm1b_auto_bss]\nentries:")
        lf_lines.extend(f"    {s}+" for s in bss_set)
        lf_lines.append("")
        scheme_entries.append("    fm1b_auto_bss -> extern_ram")
    lf_lines.append("[scheme:p4_fm1_base_extram]\nentries:")
    lf_lines.extend(scheme_entries)
    lf_lines.append("\n[mapping:p4_fm1_base_bss]\narchive: libmain.a\nentries:\n    * (p4_fm1_base_extram)\n")
    (main_dir / "p4_fm1_base.lf").write_text("\n".join(lf_lines), encoding="utf-8")

    flags = ["-DPLAT_HOST=1", "-DPLAT_WEB=1", "-DFM1B_BUILD=1u", "-Wno-error", "-w"]
    if conf.get("app_end"):
        flags.append(f"-DFM1B_APP_END={int(conf['app_end'])}u")
    if conf.get("resources"):
        flags.append("-DFM1B_RES=1")
    if conf.get("ble"):
        flags.append("-DFM1B_BLE=0")
    for cf in conf.get("o2_cflags", []):
        if isinstance(cf, str) and cf.startswith("-D"):
            flags.append(cf)

    c_srcs = ['"fm1_base_p4_wrap.c"'] + [f'"{s}"' for s in o2_srcs if s.suffix.lower() == ".c"]
    cpp_srcs = [f'"{s}"' for s in o2_srcs if s.suffix.lower() in (".cpp", ".cc", ".cxx")]
    cpp_prop = ""
    if cpp_srcs:
        cpp_flags = [*flags, "-fpermissive"]
        cpp_prop = (
            f"\nset_source_files_properties(\n    {' '.join(cpp_srcs)}\n"
            f"    PROPERTIES COMPILE_OPTIONS \"{';'.join(cpp_flags)}\"\n)\n"
        )

    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
{chr(10).join(src_lines)}
    INCLUDE_DIRS
{chr(10).join(inc_lines)}
    LDFRAGMENTS
        "p4_fm1_base.lf"
    REQUIRES
        layer1
        layer2-fm1
)

set_source_files_properties(
    {' '.join(c_srcs)}
    PROPERTIES COMPILE_OPTIONS "{';'.join(flags)}"
)
{cpp_prop}""", encoding="utf-8")


def generate_fm1_open_project(repo_dir: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    main_dir = proj_dir / "main"
    main_dir.mkdir(parents=True, exist_ok=True)
    app_srcs = sorted((repo_dir / "app").rglob("*.c")) if (repo_dir / "app").exists() else []

    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    shutil.copy2(ROOT / "firmware" / "p4-base" / "sdkconfig.defaults", proj_dir / "sdkconfig.defaults")

    (main_dir / "p4_port_entry.c").write_text(f"""#include "esp_log.h"
#include "p4synth_fm1/fm1_virt.h"
#include "fm1_engine_control.h"

void app_main(void)
{{
    ESP_LOGI("p4_port", "=== P4-1 Synth Layer 2: Running '{app_name}' (fm1-open) ===");
    ESP_ERROR_CHECK(fm1_virt_init(FM1_ADAPTER_FM1_OPEN, "{app_name}"));
    fm1_open_engine_init(FM1_VIRT_SAMPLE_RATE);
}}
""", encoding="utf-8")

    src_lines = [
        '        "p4_port_entry.c"',
        f'        "{ROOT / "sdk" / "layer2-fm1" / "adapters" / "fm1-open" / "fm1_open_p4.c"}"',
    ] + [f'        "{s}"' for s in app_srcs]

    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
{chr(10).join(src_lines)}
    INCLUDE_DIRS
        "."
        "{ROOT / 'sdk' / 'layer2-fm1' / 'adapters' / 'fm1-open' / 'include'}"
        "{repo_dir / 'app'}"
    REQUIRES
        layer1
        layer2-fm1
)
""", encoding="utf-8")


PLAY_INDEX_URL = "https://play.thefirmwarehub.com/firmware/index.json"
PLAY_BASE_URL  = "https://play.thefirmwarehub.com/"


def fetch_play_index() -> list[dict]:
    cache = BUILD_ROOT / "play_index.json"
    BUILD_ROOT.mkdir(parents=True, exist_ok=True)
    if not cache.exists() or (time.time() - cache.stat().st_mtime > 24 * 3600):
        try:
            req = urllib.request.Request(PLAY_INDEX_URL, headers={"User-Agent": "p4-port/3.0"})
            with urllib.request.urlopen(req, timeout=15) as resp:
                cache.write_bytes(resp.read())
        except Exception as e:
            print(f"p4-port L3: could not fetch play index: {e}", file=sys.stderr)
            return []
    try:
        return json.loads(cache.read_text(encoding="utf-8"))
    except Exception:
        return []


def resolve_wasm_for_firmware(fw_id: str, wasm_arg: str | None) -> pathlib.Path | None:
    """Resolve a .wasm / .aot binary from explicit arg or Firmware Hub play index."""
    wasm_dir = BUILD_ROOT / "wasm"
    wasm_dir.mkdir(parents=True, exist_ok=True)

    if wasm_arg:
        p = pathlib.Path(wasm_arg)
        if p.exists():
            return p.resolve()
        if wasm_arg.startswith("http://") or wasm_arg.startswith("https://"):
            dst = wasm_dir / f"{fw_id}.wasm"
            req = urllib.request.Request(wasm_arg, headers={"User-Agent": "p4-port/3.0"})
            with urllib.request.urlopen(req, timeout=30) as resp:
                dst.write_bytes(resp.read())
            return dst

    # Look up in play.thefirmwarehub.com/firmware/index.json
    entries = fetch_play_index()
    key = fw_id.lower().replace("_", "-")
    match = None
    for e in entries:
        eid = str(e.get("id", "")).lower()
        hub = str(e.get("hub", "")).lower()
        if eid == key or eid == f"{key}-vibe" or f"/{key}/" in hub:
            match = e
            break
    if not match or not match.get("file"):
        return None

    url = PLAY_BASE_URL + str(match["file"]).lstrip("/")
    dst = wasm_dir / f"{fw_id}.wasm"
    if not dst.exists():
        print(f"p4-port L3: downloading universal WASM -> {url}")
        req = urllib.request.Request(url, headers={"User-Agent": "p4-port/3.0"})
        with urllib.request.urlopen(req, timeout=30) as resp:
            dst.write_bytes(resp.read())
    return dst


def _read_leb128(buf: bytes, pos: int, signed: bool = False) -> tuple[int, int]:
    res, shift = 0, 0
    while True:
        b = buf[pos]
        pos += 1
        res |= (b & 0x7F) << shift
        shift += 7
        if not (b & 0x80):
            if signed and shift < 64 and (b & 0x40):
                res |= -(1 << shift)
            return res, pos


def _write_leb128(val: int) -> bytes:
    out = bytearray()
    while True:
        b = val & 0x7F
        val >>= 7
        if val:
            out.append(b | 0x80)
        else:
            out.append(b)
            return bytes(out)


def _find_wamrc() -> str | None:
    w = shutil.which("wamrc")
    if w:
        return w
    local = pathlib.Path.home() / ".local" / "bin" / "wamrc"
    return str(local) if local.exists() else None


def _wasm_static_footprint_kb(wasm_bytes: bytes) -> int:
    """Inspect Section 6 (Globals: __stack_pointer / __heap_base / __data_end) to measure
    true static memory footprint separately from VIBE Box 'memory_whole' sample pool."""
    pos = 8
    max_static = 0
    while pos < len(wasm_bytes):
        sid = wasm_bytes[pos]
        pos += 1
        slen, pos = _read_leb128(wasm_bytes, pos)
        end = pos + slen
        if sid == 6:
            sp = pos
            cnt, sp = _read_leb128(wasm_bytes, sp)
            for _ in range(cnt):
                sp += 2  # valtype + mut
                op = wasm_bytes[sp]
                sp += 1
                if op == 0x41:
                    val, sp = _read_leb128(wasm_bytes, sp, signed=True)
                    if 0 < val < 256 * 1024 * 1024:
                        max_static = max(max_static, val)
                elif op == 0x42:
                    _, sp = _read_leb128(wasm_bytes, sp, signed=True)
                while sp < end and wasm_bytes[sp] != 0x0B:
                    sp += 1
                sp += 1
        pos = end
    return (max_static + 1023) // 1024


def patch_wasm_for_p4(wasm_bytes: bytes, max_psram_mb: int = 16) -> tuple[bytes, int, int]:
    """Patch Section 5 (Memory) init_pages/max_pages so WAMR linear memory fits ESP32-P4 32 MB PSRAM.
    For VIBE Box 'memory_whole' builds (e.g. obervave 320 MB with 4.6 MB static __heap_base),
    clamps init_pages & max_pages down to max_psram_mb as long as static footprint fits!"""
    if len(wasm_bytes) < 8 or wasm_bytes[:4] != b"\x00asm":
        return wasm_bytes, 0, 0

    static_kb = _wasm_static_footprint_kb(wasm_bytes)
    if static_kb > (max_psram_mb - 2) * 1024:
        raise ValueError(
            f"WASM static footprint is {static_kb // 1024} MB (exceeds {max_psram_mb - 2} MB PSRAM limit)"
        )

    out = bytearray(wasm_bytes[:8])
    pos = 8
    init_kb = 0
    max_kb = 0
    max_pages_cap = max_psram_mb * 16  # 16 pages = 1 MB (64 KB/page)

    while pos < len(wasm_bytes):
        sid = wasm_bytes[pos]
        pos += 1
        slen, pos = _read_leb128(wasm_bytes, pos)
        sec_data = wasm_bytes[pos:pos + slen]
        pos += slen

        if sid == 5 and len(sec_data) >= 3:
            cnt, j = _read_leb128(sec_data, 0)
            if cnt == 1:
                flags = sec_data[j]
                j += 1
                init_p, j = _read_leb128(sec_data, j)
                has_max = bool(flags & 0x01)
                max_p = _read_leb128(sec_data, j)[0] if has_max else init_p

                new_init = min(init_p, max_pages_cap)
                init_kb = new_init * 64
                if has_max:
                    # Give +2 MB headroom above init_pages, capped at max_psram_mb
                    new_max = min(max_p, max_pages_cap, max(new_init + 32, new_init))
                    max_kb = new_max * 64
                    new_sec = bytearray()
                    new_sec.extend(_write_leb128(1))
                    new_sec.append(flags)
                    new_sec.extend(_write_leb128(new_init))
                    new_sec.extend(_write_leb128(new_max))
                    sec_data = bytes(new_sec)
                else:
                    max_kb = init_kb
                    new_sec = bytearray()
                    new_sec.extend(_write_leb128(1))
                    new_sec.append(flags)
                    new_sec.extend(_write_leb128(new_init))
                    sec_data = bytes(new_sec)

        out.append(sid)
        out.extend(_write_leb128(len(sec_data)))
        out.extend(sec_data)

    return bytes(out), init_kb, max_kb


def generate_wasm_vibe_project(wasm_path: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    """Level 3 Universal Catch-All: compiles .wasm -> zero-relocation RV32IMAFC Flash-XIP .aot via wamrc."""
    main_dir = proj_dir / "main"
    main_dir.mkdir(parents=True, exist_ok=True)

    aot_dst = main_dir / "module.aot"
    if wasm_path.suffix == ".aot":
        shutil.copy2(wasm_path, aot_dst)
    else:
        wamrc = _find_wamrc()
        if not wamrc:
            raise RuntimeError(
                "Level 3 requires WAMR 2.4.0 'wamrc' (install to ~/.local/bin/wamrc) for native RV32IMAFC XIP AOT!"
            )
        raw_wasm = wasm_path.read_bytes()
        static_kb = _wasm_static_footprint_kb(raw_wasm)
        patched_wasm, init_kb, max_kb = patch_wasm_for_p4(raw_wasm, max_psram_mb=16)
        print(
            f"p4-port L3: WASM static={static_kb} KB, linear mem init={init_kb} KB, max={max_kb} KB (fits 32 MB PSRAM)"
        )
        patched_tmp = main_dir / "module_patched.wasm"
        patched_tmp.write_bytes(patched_wasm)
        hwfp_intrinsics = (
            "i64.common,f64.common,f32xi64,f64xi32,f64xi64,"
            "f32.const,f64.const,f32.ceil,f32.floor,f32.trunc,f32.rint,"
            "f32_demote_f64,f64_promote_f32,i32.ctz,i64.ctz"
        )
        used_intr = "rv32f-hwfp"
        res = None
        for intr_mode, intr_val in [("rv32f-hwfp", hwfp_intrinsics), ("all", "all")]:
            res = subprocess.run([
                wamrc,
                "--target=riscv32",
                "--target-abi=ilp32f",
                "--cpu=generic-rv32",
                "--cpu-features=+m,+a,+f,+c",
                "--xip",
                f"--enable-builtin-intrinsics={intr_val}",
                "--opt-level=3",
                "--size-level=2",
                "-o", str(aot_dst),
                str(patched_tmp),
            ], capture_output=True, text=True)
            if res.returncode == 0 and aot_dst.exists() and "text relocations in .rela.text" not in (res.stdout + res.stderr):
                used_intr = intr_mode
                break
        patched_tmp.unlink(missing_ok=True)
        if not res or res.returncode != 0 or not aot_dst.exists():
            raise RuntimeError(f"wamrc XIP AOT compile failed:\n{res.stdout if res else ''}\n{res.stderr if res else ''}")
        if "text relocations in .rela.text" in (res.stdout + res.stderr):
            raise RuntimeError(f"wamrc emitted non-XIP text relocations:\n{res.stdout}\n{res.stderr}")
        print(
            f"p4-port L3: XIP AOT-compiled {wasm_path.name} -> native RV32IMAFC ({aot_dst.stat().st_size // 1024} KB, 0 relocs, intr={used_intr})"
        )

    # Embed module.aot directly into executable .text.wamr_aot -> .flash.text (8-byte aligned, R+X PMP!)
    (main_dir / "module_aot.S").write_text(
        '    .section .text.wamr_aot, "ax", @progbits\n'
        '    .balign 8\n'
        '    .global p4_wasm_module_start\n'
        '    .global p4_wasm_module_end\n'
        'p4_wasm_module_start:\n'
        f'    .incbin "{aot_dst}"\n'
        'p4_wasm_module_end:\n',
        encoding="utf-8",
    )

    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    base_cfg = (ROOT / "firmware" / "p4-base" / "sdkconfig.defaults").read_text(encoding="utf-8")
    wamr_cfg = (
        "\n# Level 3 Universal WAMR Flash-XIP AOT Runtime (ESP32-P4 RISC-V)\n"
        "# CONFIG_WAMR_ENABLE_INTERP is not set\n"
        "CONFIG_WAMR_ENABLE_AOT=y\n"
        "CONFIG_WAMR_ENABLE_LIBC_BUILTIN=y\n"
        "CONFIG_WAMR_ENABLE_SHARED_MEMORY=y\n"
        "CONFIG_WAMR_ENABLE_REF_TYPES=y\n"
        "# CONFIG_WAMR_ENABLE_LIBC_WASI is not set\n"
        "# CONFIG_WAMR_ENABLE_LIB_PTHREAD is not set\n"
        "# CONFIG_WAMR_ENABLE_APP_FRAMEWORK is not set\n"
    )
    (proj_dir / "sdkconfig.defaults").write_text(base_cfg + wamr_cfg, encoding="utf-8")

    (main_dir / "idf_component.yml").write_text(
        "dependencies:\n"
        "  espressif/wasm-micro-runtime: \"^2.4.0\"\n",
        encoding="utf-8",
    )

    host_src = ROOT / "sdk" / "layer2-fm1" / "adapters" / "wasm-vibe" / "vibe_wasm_p4.c"
    compat_h = ROOT / "sdk" / "layer2-fm1" / "adapters" / "wasm-vibe" / "wamr_idf6_compat.h"
    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
        "{host_src}"
        "module_aot.S"
    INCLUDE_DIRS
        "."
    REQUIRES
        layer1
        layer2-fm1
        espressif__wasm-micro-runtime
)

target_compile_definitions(${{COMPONENT_LIB}} PRIVATE P4_WASM_APP_NAME="{app_name.upper()}")
idf_component_get_property(wamr_lib espressif__wasm-micro-runtime COMPONENT_LIB)
target_compile_options(${{wamr_lib}} PRIVATE -include "{compat_h}" -Wno-error)
""", encoding="utf-8")


def run_idf_build(proj_dir: pathlib.Path, flash_port: str | None) -> int:
    # Wipe incomplete build/ directory if build.ninja is missing (prevents ninja crash after aborted CMake)
    bdir = proj_dir / "build"
    if bdir.exists() and not (bdir / "build.ninja").exists():
        shutil.rmtree(bdir, ignore_errors=True)
    activate = find_idf_activate_script()
    prefix = f"source '{activate}' >/dev/null && " if activate else ""
    idf_action = f"-p {flash_port} flash" if flash_port else "build"
    cmd = f"{prefix}idf.py -DIDF_TARGET=esp32p4 {idf_action}"
    print(f">>> [{proj_dir}] {cmd}")
    return subprocess.run(["bash", "-lc", cmd], cwd=str(proj_dir)).returncode


def main() -> int:
    parser = argparse.ArgumentParser(
        prog="p4-port",
        description="3-Tier FM-1 Firmware Porter for P4-1 Synth (L2 Native Host -> L1 BSP -> L3 WAMR Catch-All)",
    )
    sub = parser.add_subparsers(dest="cmd", required=True)

    p_det = sub.add_parser("detect", help="Detect FM-1 SDK/HAL adapter family for a repo")
    p_det.add_argument("source", help="Path, Git URL, or .wasm file")

    sub.add_parser("list-adapters", help="List supported Layer 2 FM-1 adapter families")

    p_build = sub.add_parser("build", help="Compile an unmodified FM-1 repo or .wasm to ESP32-P4")
    p_build.add_argument("source", help="Local path, Git URL, or .wasm file")
    p_build.add_argument("--adapter", choices=["auto", "fm1-base", "felucca-bsp", "sloop3-hal", "fm1-open", "wasm-vibe"], default="auto")
    p_build.add_argument("--fw-id", default="", help="Firmware Hub ID (used for Level 3 WASM catch-all lookup)")
    p_build.add_argument("--wasm", default=None, help="Explicit .wasm/.aot path or URL for Level 3")
    p_build.add_argument("--allow-wasm", action="store_true", help="Auto-approve Level 3 WAMR catch-all fallback without prompting")
    p_build.add_argument("--no-wasm", action="store_true", help="Never prompt or fall back to Level 3 WAMR (CI / native-only mode)")
    p_build.add_argument("--flash", "-p", default=None, help="Optional serial port to flash immediately (e.g. /dev/ttyACM0)")

    args = parser.parse_args()

    if args.cmd == "list-adapters":
        print("Layer 2 FM-1 Porting Tiers & Adapters:")
        for name, markers in ADAPTER_SIGNATURES:
            lvl, kind, desc = ADAPTER_TIERS[name]
            print(f"  [{lvl}: {kind:14s}]  {name:12s}  {desc}")
            print(f"                             markers: {', '.join(markers)}")
        lvl, kind, desc = ADAPTER_TIERS["wasm-vibe"]
        print(f"  [{lvl}: {kind:14s}]  {'wasm-vibe':12s}  {desc}")
        return 0

    src_path = pathlib.Path(args.source)
    is_direct_wasm = src_path.suffix in (".wasm", ".aot") and src_path.exists()
    repo_dir = src_path.resolve() if is_direct_wasm else resolve_source(args.source)
    adapter = "wasm-vibe" if is_direct_wasm else (
        detect_adapter(repo_dir) if getattr(args, "adapter", "auto") == "auto" else args.adapter
    )

    if args.cmd == "detect":
        print(f"Repo:    {repo_dir}")
        print(f"Adapter: {adapter}")
        print(f"Tier:    {format_adapter_tier(adapter)}")
        if adapter == "unknown":
            print("Hint:    No Level 1 or Level 2 native adapter matched. You can still try Level 3")
            print("         (WAMR) during `build` (interactive prompt, --allow-wasm, or --adapter wasm-vibe).")
        return 0 if adapter != "unknown" else 2

    if args.cmd == "build":
        app_name = (args.fw_id or repo_dir.stem if is_direct_wasm else repo_dir.name)
        proj_dir = BUILD_ROOT / "projects" / app_name
        used_adapter = adapter
        rc = 1

        # Tier 1 (Level 2: fm1-base / sloop3-hal) & Tier 2 (Level 1: felucca-bsp / fm1-open)
        if adapter in ("fm1-base", "sloop3-hal", "felucca-bsp", "fm1-open"):
            tier = format_adapter_tier(adapter)
            print(f"=== p4-port [{tier}]: porting '{app_name}' (adapter={adapter}, zero upstream edits) ===")
            if adapter == "fm1-base":
                generate_fm1_base_project(repo_dir, proj_dir, app_name)
            elif adapter == "sloop3-hal":
                generate_sloop3_project(repo_dir, proj_dir, app_name)
            elif adapter == "felucca-bsp":
                generate_felucca_project(repo_dir, proj_dir, app_name)
            elif adapter == "fm1-open":
                generate_fm1_open_project(repo_dir, proj_dir, app_name)
            rc = run_idf_build(proj_dir, args.flash)

        # Tier 3 (Level 3: WAMR Catch-All) — explicit, --allow-wasm, or interactive confirmation
        try_level3 = False
        if rc != 0:
            if adapter == "wasm-vibe":
                try_level3 = True
            elif args.adapter == "auto" and not args.no_wasm:
                if args.allow_wasm:
                    try_level3 = True
                else:
                    reason = (
                        f"No Level 1/2 native adapter matched '{app_name}'."
                        if adapter == "unknown"
                        else f"Native {format_adapter_tier(adapter)} build failed for '{app_name}'."
                    )
                    try_level3 = prompt_level3_fallback(app_name, reason)

        if rc != 0 and try_level3:
            fw_key = args.fw_id or app_name
            wasm_file = repo_dir if is_direct_wasm else resolve_wasm_for_firmware(fw_key, args.wasm)
            if wasm_file:
                print(f"\n=== p4-port [{format_adapter_tier('wasm-vibe')}]: building WAMR host for '{app_name}' ===")
                used_adapter = "wasm-vibe"
                l3_proj = BUILD_ROOT / "projects" / f"{app_name}_l3"
                generate_wasm_vibe_project(wasm_file, l3_proj, app_name)
                rc = run_idf_build(l3_proj, args.flash)
                if rc == 0:
                    proj_dir = l3_proj
            else:
                print(f"p4-port [Level 3 WAMR]: no universal .wasm/.aot found for '{fw_key}' (pass --wasm <path-or-url>)", file=sys.stderr)

        if rc != 0:
            return rc

        DIST.mkdir(exist_ok=True)
        bin_name = f"p4_port_{app_name.replace('-', '_')}.bin"
        src_bin = proj_dir / "build" / bin_name
        if src_bin.exists():
            dst_bin = DIST / f"p4-{app_name}.bin"
            shutil.copy2(src_bin, dst_bin)
            print(f"\nSUCCESS [{format_adapter_tier(used_adapter)} / {used_adapter}]! '{app_name}' compiled for ESP32-P4 -> {dst_bin}")
        return 0

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
