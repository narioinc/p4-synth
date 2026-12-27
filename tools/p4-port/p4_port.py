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
    std_prefixes = (".text", ".rodata", ".data", ".bss", ".noinit", ".iram", ".dram", ".flash", ".rtc", ".init", ".fini")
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
                if not sec or any(sec == p or sec.startswith(p + ".") for p in std_prefixes):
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
        res = subprocess.run([gen_py, "-c", runner], cwd=str(repo_dir), check=False)
        if res.returncode == 0 and any(gen_dir.glob("*.h")):
            print(f"p4-port v2: dynamically ran upstream tools/build.py:generate() -> {gen_dir}")
            return

    # Fallback for repos without tools/build.py:generate()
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
            subprocess.run([gen_py, str(sp), *extra_args], cwd=str(repo_dir), check=False)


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

    # Auto-discover unity entry .c file in firmware/src/ (felucca.c, main.c, or whichever defines fm1_main)
    unit_src = None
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

    (main_dir / "CMakeLists.txt").write_text(f"""idf_component_register(
    SRCS
        "p4_port_entry.c"
        "felucca_p4_wrap.c"
        "{ROOT / 'sdk' / 'layer2-fm1' / 'adapters' / 'felucca-bsp' / 'felucca_bsp_p4.c'}"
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
    "felucca_p4_wrap.c"
    PROPERTIES COMPILE_OPTIONS "-DFELUCCA_CPU1=0;-DFELUCCA_DUAL_CORE=0;-DFELUCCA_HOTRAM=0;-DFELUCCA_OTA=0;-DFELUCCA_UAC=0;-DFELUCCA_UART=0;-DFELUCCA_CDC=0;-Wno-error;-w"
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

    # Collect optional o2 C files listed in app/fm1.toml (e.g. ["engine.c", "dsp/..."])
    o2_srcs = []
    for rel in conf.get("o2", []):
        p = app_dir / rel
        if p.exists():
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

    src_lines = ['        "fm1_base_p4_wrap.c"'] + [f'        "{s}"' for s in o2_srcs]
    inc_lines = [f'        "{d}"' for d in inc_dirs]

    # Place all fm1-base simulator + app .bss in 32 MB PSRAM so internal DMA SRAM stays wide open!
    (main_dir / "p4_fm1_base.lf").write_text(
        "[scheme:p4_fm1_base_extram]\n"
        "entries:\n"
        "    bss -> extern_ram\n\n"
        "[mapping:p4_fm1_base_bss]\n"
        "archive: libmain.a\n"
        "entries:\n"
        "    * (p4_fm1_base_extram)\n",
        encoding="utf-8",
    )

    flags = ["-DPLAT_HOST=1", "-DPLAT_WEB=1", "-DFM1B_BUILD=1u", "-Wno-error", "-w"]
    if conf.get("app_end"):
        flags.append(f"-DFM1B_APP_END={int(conf['app_end'])}u")
    if conf.get("resources"):
        flags.append("-DFM1B_RES=1")
    if conf.get("ble"):
        flags.append("-DFM1B_BLE=0")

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
    "fm1_base_p4_wrap.c" {' '.join(f'"{s}"' for s in o2_srcs)}
    PROPERTIES COMPILE_OPTIONS "{';'.join(flags)}"
)
""", encoding="utf-8")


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


def generate_wasm_vibe_project(wasm_path: pathlib.Path, proj_dir: pathlib.Path, app_name: str) -> None:
    """Level 3 Universal Catch-All: embeds .wasm (or wamrc AOT .aot) in a WAMR ESP32-P4 host."""
    main_dir = proj_dir / "main"
    main_dir.mkdir(parents=True, exist_ok=True)

    embed_dst = main_dir / "module.wasm"
    wamrc = shutil.which("wamrc")
    if wamrc and wasm_path.suffix == ".wasm":
        aot_tmp = main_dir / "module.aot"
        res = subprocess.run([
            wamrc, "--target=riscv32", "--cpu=generic-rv32",
            "--cpu-features=+m,+a,+f,+c", "-o", str(aot_tmp), str(wasm_path),
        ], capture_output=True, text=True)
        if res.returncode == 0 and aot_tmp.exists():
            shutil.move(str(aot_tmp), str(embed_dst))
            print(f"p4-port L3: AOT-compiled {wasm_path.name} -> native RV32IMAFC ({embed_dst.stat().st_size // 1024} KB)")
        else:
            shutil.copy2(wasm_path, embed_dst)
            print(f"p4-port L3: wamrc AOT failed, falling back to WAMR Fast Interpreter ({embed_dst.stat().st_size // 1024} KB)")
    else:
        shutil.copy2(wasm_path, embed_dst)
        print(f"p4-port L3: embedding {wasm_path.name} for WAMR Fast Interpreter ({embed_dst.stat().st_size // 1024} KB)")

    (proj_dir / "CMakeLists.txt").write_text(f"""cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS
    "{ROOT / 'sdk' / 'layer1'}"
    "{ROOT / 'sdk' / 'layer2-fm1'}"
)
include($ENV{{IDF_PATH}}/tools/cmake/project.cmake)
project(p4_port_{app_name.replace('-', '_')})
""", encoding="utf-8")

    shutil.copy2(ROOT / "firmware" / "p4-base" / "partitions.csv", proj_dir / "partitions.csv")
    # Base sdkconfig + WAMR Fast Interpreter & AOT enabled on ESP32-P4
    base_cfg = (ROOT / "firmware" / "p4-base" / "sdkconfig.defaults").read_text(encoding="utf-8")
    wamr_cfg = (
        "\n# Level 3 Universal WAMR Runtime (ESP32-P4 RISC-V)\n"
        "CONFIG_WAMR_ENABLE_INTERP=y\n"
        "CONFIG_WAMR_INTERP_FAST=y\n"
        "CONFIG_WAMR_ENABLE_AOT=y\n"
        "CONFIG_WAMR_ENABLE_LIBC_BUILTIN=y\n"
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
    INCLUDE_DIRS
        "."
    EMBED_FILES
        "module.wasm"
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
    p_build.add_argument("--no-wasm-fallback", action="store_true", help="Disable Level 3 WAMR catch-all fallback")
    p_build.add_argument("--flash", "-p", default=None, help="Optional serial port to flash immediately (e.g. /dev/ttyACM0)")

    args = parser.parse_args()

    if args.cmd == "list-adapters":
        for name, markers in ADAPTER_SIGNATURES:
            print(f"  {name:14s}  markers: {', '.join(markers)}")
        print("  wasm-vibe       Level 3 universal WAMR catch-all (.wasm / .aot / Firmware Hub)")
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
        return 0 if adapter != "unknown" else 2

    if args.cmd == "build":
        app_name = (args.fw_id or repo_dir.stem if is_direct_wasm else repo_dir.name)
        proj_dir = BUILD_ROOT / "projects" / app_name
        used_adapter = adapter
        rc = 1

        # Tier 1 (Level 2: fm1-base / sloop3-hal) & Tier 2 (Level 1: felucca-bsp / fm1-open)
        if adapter in ("fm1-base", "sloop3-hal", "felucca-bsp", "fm1-open"):
            tier = "Level 2 (Portable Host)" if adapter in ("fm1-base", "sloop3-hal") else "Level 1 (BSP Shim)"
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

        # Tier 3 (Level 3: Universal WAMR Catch-All) if explicitly selected OR if L2/L1 failed/unknown
        if rc != 0 and (adapter == "wasm-vibe" or (args.adapter == "auto" and not args.no_wasm_fallback)):
            fw_key = args.fw_id or app_name
            wasm_file = repo_dir if is_direct_wasm else resolve_wasm_for_firmware(fw_key, args.wasm)
            if wasm_file:
                print(f"\n=== p4-port [Level 3 Catch-All]: native port failed/unknown -> building WAMR host for '{app_name}' ===")
                used_adapter = "wasm-vibe"
                l3_proj = BUILD_ROOT / "projects" / f"{app_name}_l3"
                generate_wasm_vibe_project(wasm_file, l3_proj, app_name)
                rc = run_idf_build(l3_proj, args.flash)
                if rc == 0:
                    proj_dir = l3_proj
            else:
                print(f"p4-port L3: no universal .wasm found for '{fw_key}'", file=sys.stderr)

        if rc != 0:
            return rc

        DIST.mkdir(exist_ok=True)
        bin_name = f"p4_port_{app_name.replace('-', '_')}.bin"
        src_bin = proj_dir / "build" / bin_name
        if src_bin.exists():
            dst_bin = DIST / f"p4-{app_name}.bin"
            shutil.copy2(src_bin, dst_bin)
            print(f"\nSUCCESS [{used_adapter}]! '{app_name}' compiled for ESP32-P4 -> {dst_bin}")
        return 0

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
