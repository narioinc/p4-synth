---
sidebar_position: 7
title: Run Layer 1 Synths in Browser (WASM)
---

# Run Layer 1 Synths in Your Browser (Local WASM Preview)

You can compile and test unmodified **Layer 1 SDK** example synths (such as **`p4-drums`** and **`p4-chop`**) directly in Chrome or Edge using **WebAssembly (Emscripten)** — with full `1280×720` interactive canvas touch, 48 kHz stereo Web Audio, computer keyboard pads, and live **Web MIDI** support for USB controllers like the **M-VAVE SMC-PAD** and **Akai MPK Mini Mk4**.

> **Note:** WASM builds are generated **locally** on your machine (into gitignored `.p4-wasm-build/`) and are not built on GitHub Actions. Existing ESP-IDF firmware builds are completely untouched.

---

## 1. Prerequisites (Install Emscripten Once)

Install the [Emscripten SDK (`emsdk`)](https://emscripten.org/docs/getting_started/downloads.html) so `emcc` is available in your shell:

```bash
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install latest
./emsdk activate latest
source ./emsdk_env.sh
```

Verify `emcc` is active:

```bash
emcc --version
```

---

## 2. Build & Launch Any Layer 1 Example Synth

From the root of the `p4-synth` repository, run `tools/p4-wasm/build_wasm.py` with the `--serve` flag:

```bash
# Example 1: P4-DRUMS (16-Voice Drum Machine & 16-Step Sequencer)
python3 tools/p4-wasm/build_wasm.py examples/p4-drums --serve

# Example 2: P4-CHOP (Sample Slicer & WSOLA Time-Stretcher)
python3 tools/p4-wasm/build_wasm.py examples/p4-chop --serve
```

You can also choose a custom port with `--port 8090`, or omit `--serve` to only generate `.p4-wasm-build/<synth>/{index.html,app.js,synth.js,synth.wasm}`.

---

## 3. Test in Your Browser

1. Open **`http://localhost:8080`** in **Chrome** or **Edge** (recommended for Web MIDI API support).
2. Click **`Start Audio (48 kHz)`** in the top bar to unlock Web Audio playback.
3. Interact directly with the **`1280×720` canvas** using your mouse or touchscreen (all pads, step buttons, sliders, and transport buttons work 1:1).
4. **Play with a USB MIDI Controller (Optional)**:
   - Plug in an **M-VAVE SMC-PAD**, **Akai MPK Mini Mk4**, **Akai MPD218**, or any class-compliant USB-MIDI controller.
   - Select it from the **`Web MIDI`** dropdown in the top bar.
5. **Play with Your Computer Keyboard**:
   - `Z X C V` → Pads 1–4 (Notes `36–39`: 808 Kick, 909 Kick, Snare, Clap)
   - `A S D F` → Pads 5–8 (Notes `40–43`: Rim, Snap, Closed Hat, Pedal Hat)
   - `Q W E R` → Pads 9–12 (Notes `44–47`: Open Hat, Low/Mid/High Toms)
   - `1 2 3 4` → Pads 13–16 (Notes `48–51`: Cowbell, Clave, Shaker, Crash)

---

## 4. How It Works Without Breaking ESP-IDF Firmware

- **`sdk/layer1-wasm/shims/`**: Emscripten-only shim headers (`esp_err.h`, `esp_log.h`, `esp_heap_caps.h`, `esp_timer.h`, `esp_dsp.h`, `freertos/*.h`) that map `vTaskDelay()` via Emscripten `ASYNCIFY` so unmodified `app_main()` loops run as-is.
- **`sdk/layer1-wasm/src/p4_wasm_platform.c`**: Replaces only the ESP32-P4 hardware-bound drivers (I2S/ES8311, MIPI-DSI, GT9271, USB-HS MIDI, SDMMC/OTA/NVS) with Web Audio, Canvas RGBA, Pointer Events, Web MIDI, and MEMFS `/sdcard`.
- **Portable Layer 1 modules** (`sdk/layer1/dsp/*.c`, `display/p4_display.c`, `p4_ui_widgets.c`, `p4_splash.c`, `midi/p4_midi_surface.c` + controller profiles) are compiled directly from `sdk/layer1/` with zero duplication and zero edits to ESP-IDF `CMakeLists.txt`.
