#!/usr/bin/env python3
"""
Local WebAssembly (Emscripten) builder & preview server for P4-1 Synth Layer 1 firmwares.

Compiles unmodified Layer 1 example synths (e.g. examples/p4-drums, examples/p4-chop)
against sdk/layer1 portable DSP/GFX/MIDI modules + sdk/layer1-wasm platform shims,
writing output to gitignored .p4-wasm-build/<synth>/ and optionally serving it locally.

Usage:
  python3 tools/p4-wasm/build_wasm.py examples/p4-drums --serve
"""

import argparse
import functools
import glob
import http.server
import os
import pathlib
import shutil
import socketserver
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent.parent
LAYER1 = ROOT / "sdk" / "layer1"
LAYER1_WASM = ROOT / "sdk" / "layer1-wasm"
WEB_TEMPLATE = ROOT / "tools" / "p4-wasm" / "web"
BUILD_ROOT = ROOT / ".p4-wasm-build"


def collect_portable_layer1_sources() -> list[str]:
    """Collect pure-C portable Layer 1 SDK modules (never touches ESP-IDF hardware drivers)."""
    sources = []
    # All 26+ Layer 1 DSP modules
    sources.extend(sorted(glob.glob(str(LAYER1 / "dsp" / "*.c"))))
    # Portable display framebuffer, 2D GFX, widgets, splash, waveform peaks
    for rel in [
        "display/p4_display.c",
        "display/p4_ui_widgets.c",
        "display/p4_wt_ui.c",
        "display/p4_wav_peaks.c",
        "display/p4_splash.c",
        "midi/p4_midi_surface.c",
        "midi/p4_sequencer.c",
        "midi/p4_midi_perf.c",
        "midi/p4_automation.c",
        "midi/p4_generative.c",
        "system/p4_profiler.c",
    ]:
        p = LAYER1 / rel
        if p.exists():
            sources.append(str(p))
    # All built-in USB-MIDI controller profiles (M-VAVE SMC-PAD, Akai MPK4, Arturia, Novation, Korg)
    sources.extend(sorted(glob.glob(str(LAYER1 / "midi" / "profiles" / "*.c"))))
    # WASM platform backend
    sources.extend(sorted(glob.glob(str(LAYER1_WASM / "src" / "*.c"))))
    return sources


def find_emcc() -> str | None:
    emcc = shutil.which("emcc")
    if emcc:
        return emcc
    for base in (pathlib.Path.home() / "emsdk", pathlib.Path.home() / ".emsdk", pathlib.Path("/opt/emsdk")):
        cand = base / "upstream" / "emscripten" / "emcc"
        if cand.is_file():
            return str(cand)
    return None


def build_synth_wasm(synth_dir: pathlib.Path, out_dir: pathlib.Path) -> pathlib.Path:
    emcc = find_emcc()
    if not emcc:
        print(
            "ERROR: 'emcc' (Emscripten) not found in PATH.\n"
            "Install emsdk and activate it first:\n"
            "  git clone https://github.com/emscripten-core/emsdk.git\n"
            "  cd emsdk && ./emsdk install latest && ./emsdk activate latest\n"
            "  source ./emsdk_env.sh",
            file=sys.stderr,
        )
        sys.exit(1)

    main_dir = synth_dir / "main"
    if not main_dir.is_dir():
        print(f"ERROR: '{main_dir}' does not exist (pass a synth folder like examples/p4-drums)", file=sys.stderr)
        sys.exit(1)

    app_sources = sorted(glob.glob(str(main_dir / "*.c")))
    if not app_sources:
        print(f"ERROR: No .c files found in {main_dir}", file=sys.stderr)
        sys.exit(1)

    out_dir.mkdir(parents=True, exist_ok=True)
    # Copy static web runner files
    for fname in ("index.html", "app.js"):
        src = WEB_TEMPLATE / fname
        if src.exists():
            shutil.copy2(src, out_dir / fname)

    exported_fns = (
        "['_main','_malloc','_free',"
        "'_p4_wasm_render_audio','_p4_wasm_get_fb_width','_p4_wasm_get_fb_height',"
        "'_p4_wasm_get_fb_rgba','_p4_wasm_touch_event','_p4_wasm_midi_rx',"
        "'_p4_wasm_midi_set_device','_p4_wasm_ctrl_set']"
    )

    cmd = [
        emcc,
        "-O2",
        "-std=gnu11",
        f"-I{main_dir}",
        f"-I{LAYER1 / 'include'}",
        f"-I{LAYER1_WASM / 'shims'}",
        "-s", "ASYNCIFY=1",
        "-s", "ASYNCIFY_STACK_SIZE=65536",
        "-s", "ALLOW_MEMORY_GROWTH=1",
        "-s", "INITIAL_MEMORY=33554432",
        "-s", "MODULARIZE=1",
        "-s", "EXPORT_NAME=createP4SynthModule",
        "-s", f"EXPORTED_FUNCTIONS={exported_fns}",
        "-s", "EXPORTED_RUNTIME_METHODS=['ccall','cwrap','HEAPF32','HEAPU8','stringToUTF8','lengthBytesUTF8']",
        "-Wno-unused-function",
        "-Wno-unused-variable",
        "-o", str(out_dir / "synth.js"),
        *app_sources,
        *collect_portable_layer1_sources(),
    ]

    print(f"=== Building WASM Web Preview for '{synth_dir.name}' ===")
    print(f"    App sources: {len(app_sources)} file(s) from {main_dir.relative_to(ROOT)}")
    print(f"    Output dir:  {out_dir.relative_to(ROOT)}")
    res = subprocess.run(cmd, cwd=str(ROOT))
    if res.returncode != 0:
        sys.exit(res.returncode)

    wasm_size = (out_dir / "synth.wasm").stat().st_size / 1024.0
    print(f"[OK] Built {out_dir / 'synth.wasm'} ({wasm_size:.1f} KB) + {out_dir / 'synth.js'}")
    return out_dir


def serve_dir(directory: pathlib.Path, port: int) -> None:
    handler = functools.partial(http.server.SimpleHTTPRequestHandler, directory=str(directory))
    socketserver.TCPServer.allow_reuse_address = True
    with socketserver.TCPServer(("127.0.0.1", port), handler) as httpd:
        print(f"\n>>> Serving P4-1 Synth WASM Preview at http://localhost:{port}/")
        print("    Press Ctrl+C to stop.\n")
        try:
            httpd.serve_forever()
        except KeyboardInterrupt:
            print("\nStopped.")


def main() -> int:
    parser = argparse.ArgumentParser(description="Build & preview Layer 1 P4-1 Synths in the browser via WASM")
    parser.add_argument("synth_dir", help="Path to synth project (e.g. examples/p4-drums, examples/p4-chop)")
    parser.add_argument("--serve", action="store_true", help="Start a local HTTP server after building")
    parser.add_argument("--port", type=int, default=8080, help="HTTP server port (default: 8080)")
    args = parser.parse_args()

    synth_path = (ROOT / args.synth_dir).resolve() if not os.path.isabs(args.synth_dir) else pathlib.Path(args.synth_dir)
    out_dir = BUILD_ROOT / synth_path.name
    build_synth_wasm(synth_path, out_dir)
    if args.serve:
        serve_dir(out_dir, args.port)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
