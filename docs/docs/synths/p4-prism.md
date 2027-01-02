---
sidebar_position: 7
title: P4-PRISM (Dual Wavetable Workstation)
---

# P4-PRISM — Dual-Oscillator Spectral & Wavetable Workstation

**Source**: [`examples/p4-prism/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-prism/main/main.c)

**P4-PRISM** is P4-Synth's flagship dual-oscillator wavetable workstation showcasing the full **`p4_wavetable.h`** + **`p4_wt_ui.h`** engine on both physical ESP32-P4 hardware (`1280×720` MIPI-DSI touch + `240×240` WebUI) and the local **WebAssembly browser preview**.

---

## Sound Engine Highlights

- **Dual Independent Live-Editable Wavetable Oscillators (`OSC A` & `OSC B`)**: Each backed by its own double-buffered 16-frame × 8-octave band-limited PSRAM pyramid (`zero-click` 64-sample live-edit crossfade while playing!).
- **Up to 7× Stereo Unison per Oscillator + Phase-Locked Sub**: Up to **90 simultaneous oscillators** across 6 polyphonic voices @ 48 kHz using L1-cache-coherent block-hoisted frame pointers.
- **10 Phase & Amplitude Warp Modes + Cross-Osc Audio-Rate FM (`OSC B → OSC A`)**: `NONE`, `ASYM`, `SYNC`, `FOLD`, `PINCH`, `MIRROR`, `WIN-SYNC` (click-free windowed formant sync), `PWM`, `FLIP`, `FM/PM` (through-zero phase modulation from OSC B), and `QUANT`.
- **Full-Screen `WAVE LAB`**:
  - **Freehand Pencil Mode**: Draw waveforms directly with your finger or mouse, protected by **6-Stage Musical Guardrails** (`SILKY` / `CRISP` / `CHIP` — cyclic seam closure, cliff anti-Gibbs easing, Savitzky-Golay touch-jitter filter, DC removal, fundamental phase lock, and constant-loudness RMS normalization).
  - **Parametric Sections Mode**: Drag section breakpoints and mid-segment curvature/tension handles (`TENSION`, `SMOOTH`, `COSINE`, `SINE-LOBE`, `PULSE`, `TRI-PEAK`, `SPLINE`) and split sections up to 16 segments.
  - **FFT Harmonic & Phase Painter**: Paint `H1..H32` harmonic magnitudes and bipolar phases with instant live IFFT sync back to the oscillator.
  - **16-Frame Keyframe Filmstrip**: Select keyframes, cycle 12 built-in section shapes, run **Spectral Morph Fill** or **Crossfade Fill** across the table, and export `.wav` wavetables (`clm ` `<!>2048` compatible) to microSD.
- **8 Curated Factory Patches**: `PRISM LEAD`, `FORMANT GROWL`, `FM CYBER BASS`, `HYPER SUPERSAW`, `GLASS BELL`, `VOCAL CHOIR`, `CHIP ARPEGGIO`, and `DEEP SUB PAD`.
- **ZDF Moog Ladder Filter, ADSR, LFO1 Mod Matrix & Stereo FX Rack**: BBD Chorus → Tape Delay → Hadamard FDN Reverb → Master Bus Compressor + live `p4_profiler.h` CPU/SRAM HUD.

---

## 3-Page Native 1280×720 Touch Workstation

![P4-PRISM 1280x720 HD Dual 3D Wavetable Workstation](/img/synths/p4-prism-main.png)

1. **`OSC / 3D`**: Side-by-side 3D Isometric Cascade viewers for `OSC A` and `OSC B` (drag `X = Warp`, `Y = Morph`), warp/unison/bank controls, dual live post-warp scopes, master oscilloscope + CPU/SRAM HUD, 6 Mix/Filter/FX sliders, `HOLD` drone button (hands-free sound while drawing waves!), and a playable 14-key touch keyboard.
2. **`WAVE LAB`**: Full-width Dual-Mode Freehand & Parametric Section Editor, `H1..H32` FFT Harmonic/Phase bar painter, 16-frame keyframe filmstrip, and one-tap `OSC A/B`, `GUARD`, `SHAPE +`, `SEC TYPE`, `SPLIT SEC`, `SPECTRAL FILL`, `XFADE FILL`, and `SAVE .WAV` controls.
3. **`MOD & FX`**: Interactive draggable `ADSR` envelope editor, stereo oscilloscope, and `LFO1 Rate/Depth`, `Chorus`, `Delay`, `Reverb`, and `Master Vol` sliders.

---

## Build, Flash & Try in Browser (WASM)

```bash
# ESP32-P4 Firmware Build & Wireless OTA into Slot 2
cd examples/p4-prism
idf.py -DIDF_TARGET=esp32p4 build
curl -X POST --data-binary @build/p4_prism.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"

# Instant Local Browser Preview (Draw waves & paint harmonics with your mouse!)
python3 tools/p4-wasm/build_wasm.py examples/p4-prism --serve
```
