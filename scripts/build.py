#!/usr/bin/env python3
"""
Unified build, flash & Wi-Fi OTA orchestrator for P4-1 Synth.
Auto-discovers EIM ESP-IDF (~/.espressif/tools/activate_idf_*.sh) or uses an
already-active IDF_PATH environment (e.g. GitHub Actions CI).
"""

import argparse
import glob
import gzip
import os
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
DIST = ROOT / "dist"


def find_idf_activate_script() -> str | None:
    if os.environ.get("IDF_ACTIVATE_SCRIPT"):
        return os.environ["IDF_ACTIVATE_SCRIPT"]
    if os.environ.get("IDF_PATH") and shutil.which("idf.py"):
        return None
    idf_path = os.environ.get("IDF_PATH")
    if idf_path:
        export_sh = os.path.join(idf_path, "export.sh")
        if os.path.exists(export_sh):
            return export_sh
    candidates = sorted(glob.glob(os.path.expanduser("~/.espressif/tools/activate_idf_*.sh")))
    if candidates:
        return candidates[-1]
    for fallback in ("/opt/esp/idf/export.sh", os.path.expanduser("~/esp/esp-idf/export.sh")):
        if os.path.exists(fallback):
            return fallback
    return None


def run_shell(cmd: str, cwd: pathlib.Path) -> None:
    print(f"\n>>> [{cwd.relative_to(ROOT)}] {cmd}")
    res = subprocess.run(["bash", "-c", cmd], cwd=str(cwd))
    if res.returncode != 0:
        sys.exit(res.returncode)


def run_idf(project_dir: pathlib.Path, target: str, idf_args: str) -> None:
    activate = find_idf_activate_script()
    prefix = f"source '{activate}' >/dev/null && " if activate else ""
    cmd = f"{prefix}idf.py -DIDF_TARGET={target} {idf_args}"
    run_shell(cmd, project_dir)


def bundle_webui_single_html() -> None:
    """Inline Vite dist CSS & JS into firmware/c6-radio/main/webui_bundle.html."""
    dist_dir = ROOT / "webui" / "dist"
    html = (dist_dir / "index.html").read_text(encoding="utf-8")

    def inline_css(m: re.Match) -> str:
        href = m.group(1).lstrip("/")
        css = (dist_dir / href).read_text(encoding="utf-8")
        return f"<style>{css}</style>"

    def inline_js(m: re.Match) -> str:
        src = m.group(1).lstrip("/")
        js = (dist_dir / src).read_text(encoding="utf-8")
        return f"<script type=\"module\">{js}</script>"

    html = re.sub(r'<link[^>]+rel="stylesheet"[^>]+href="([^"]+)"[^>]*>', inline_css, html)
    html = re.sub(r'<script[^>]+src="([^"]+)"[^>]*></script>', inline_js, html)

    out = ROOT / "firmware" / "c6-radio" / "main" / "webui_bundle.html"
    out.write_text(html, encoding="utf-8")
    out_gz = ROOT / "firmware" / "c6-radio" / "main" / "webui_bundle.html.gz"
    gz_bytes = gzip.compress(html.encode("utf-8"), compresslevel=9)
    out_gz.write_bytes(gz_bytes)
    print(f"Bundled Web UI -> {out} ({len(html)} bytes) + {out_gz.name} ({len(gz_bytes)} bytes, {100*len(gz_bytes)/max(1,len(html)):.1f}%)")


def build_webui() -> None:
    webui = ROOT / "webui"
    if not (webui / "node_modules").exists():
        run_shell("npm install", webui)
    run_shell("npm run build", webui)
    bundle_webui_single_html()


def build_p4() -> None:
    proj = ROOT / "firmware" / "p4-base"
    run_idf(proj, "esp32p4", "build")
    DIST.mkdir(exist_ok=True)
    src = proj / "build" / "p4_synth_base.bin"
    if src.exists():
        shutil.copy2(src, DIST / "p4-synth-esp32p4.bin")
        print(f"Copied -> {DIST / 'p4-synth-esp32p4.bin'}")


def build_c6() -> None:
    if not (ROOT / "firmware" / "c6-radio" / "main" / "webui_bundle.html.gz").exists():
        build_webui()
    proj = ROOT / "firmware" / "c6-radio"
    run_idf(proj, "esp32c6", "build")
    DIST.mkdir(exist_ok=True)
    src = proj / "build" / "p4_synth_c6_radio.bin"
    if src.exists():
        shutil.copy2(src, DIST / "p4-synth-esp32c6.bin")
        print(f"Copied -> {DIST / 'p4-synth-esp32c6.bin'}")


def ota_c6(host: str) -> None:
    build_webui()
    build_c6()
    bin_path = DIST / "p4-synth-esp32c6.bin"
    run_shell(f"curl -f -X POST --data-binary '@{bin_path}' http://{host}/api/ota/c6", ROOT)


def flash_c6_sdio(port: str | None) -> None:
    build_webui()
    build_c6()
    flasher = ROOT / "tools" / "c6-sdio-flasher"
    port_flag = f"-p {port}" if port else ""
    run_idf(flasher, "esp32p4", f"{port_flag} flash")
    print("\n>>> Short C6 BOOT pins now! Watching P4 -> C6 SDIO flasher output...")
    if port:
        py = os.path.expanduser("~/.espressif/tools/python/v6.1.1/venv/bin/python")
        if not os.path.exists(py):
            py = sys.executable
        watch_code = (
            "import serial, time, sys\n"
            f"s = serial.Serial({port!r}, 115200, timeout=0.2)\n"
            "t0 = time.time()\n"
            "done = False\n"
            "while time.time() - t0 < 60.0:\n"
            "    l = s.readline().decode('utf-8', 'replace')\n"
            "    if l:\n"
            "        sys.stdout.write(l)\n"
            "        sys.stdout.flush()\n"
            "    if 'C6_SDIO_FLASH_DONE' in l:\n"
            "        done = True\n"
            "        break\n"
            "s.close()\n"
            "sys.exit(0 if done else 1)\n"
        )
        res = subprocess.run([py, "-c", watch_code], cwd=str(ROOT))
        if res.returncode != 0:
            sys.exit(res.returncode)
        print("\n>>> C6 flashed over SDIO! Restoring P4 synth firmware...")
        run_idf(ROOT / "firmware" / "p4-base", "esp32p4", f"{port_flag} flash")


def set_wifi_serial(port: str, ssid: str, password: str) -> None:
    py = os.path.expanduser("~/.espressif/tools/python/v6.1.1/venv/bin/python")
    if not os.path.exists(py):
        py = sys.executable
    code = (
        "import serial, time, sys\n"
        f"s = serial.Serial({port!r}, 115200, timeout=0.2)\n"
        f"cmd = f'WIFI {ssid} {password}\\n'.encode('utf-8')\n"
        "s.write(cmd); s.flush()\n"
        "t0 = time.time()\n"
        "while time.time() - t0 < 12.0:\n"
        "    l = s.readline().decode('utf-8', 'replace')\n"
        "    if l: sys.stdout.write(l); sys.stdout.flush()\n"
        "    if 'Wi-Fi STA OK' in l: break\n"
        "s.close()\n"
    )
    subprocess.run([py, "-c", code], cwd=str(ROOT), check=True)


def build_docs() -> None:
    docs = ROOT / "docs"
    if not (docs / "node_modules").exists():
        run_shell("npm install", docs)
    run_shell("npm run build", docs)


def main() -> int:
    parser = argparse.ArgumentParser(description="Build, flash & OTA P4-1 Synth targets")
    parser.add_argument(
        "target",
        choices=["all", "p4", "c6", "webui", "docs", "flash-p4", "flash-c6", "flash-c6-sdio", "ota-c6", "set-wifi"],
        help="Target to build, flash, or OTA",
    )
    parser.add_argument("--port", "-p", default=None, help="Serial port for flashing (e.g. /dev/ttyACM0)")
    parser.add_argument("--host", default="p4-synth.local", help="Hostname/IP for C6 Wi-Fi OTA (default: p4-synth.local)")
    parser.add_argument("--ssid", default=None, help="Wi-Fi SSID for set-wifi")
    parser.add_argument("--pass", dest="password", default="", help="Wi-Fi password for set-wifi")
    args = parser.parse_args()

    if args.target in ("all", "webui"):
        build_webui()
    if args.target in ("all", "p4"):
        build_p4()
    if args.target in ("all", "c6"):
        build_c6()
    if args.target in ("all", "docs"):
        build_docs()
    if args.target == "flash-p4":
        port_flag = f"-p {args.port}" if args.port else ""
        run_idf(ROOT / "firmware" / "p4-base", "esp32p4", f"{port_flag} flash")
    if args.target == "flash-c6":
        port_flag = f"-p {args.port}" if args.port else ""
        run_idf(ROOT / "firmware" / "c6-radio", "esp32c6", f"{port_flag} flash")
    if args.target == "ota-c6":
        ota_c6(args.host)
    if args.target == "flash-c6-sdio":
        flash_c6_sdio(args.port)
    if args.target == "set-wifi":
        if not args.port or not args.ssid:
            print("Usage: scripts/build.py set-wifi -p /dev/ttyACM0 --ssid <SSID> --pass <PASS>", file=sys.stderr)
            return 1
        set_wifi_serial(args.port, args.ssid, args.password)

    print("\nBuild completed successfully.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
