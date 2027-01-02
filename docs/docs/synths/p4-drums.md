---
title: P4-DRUMS (16-Voice Drum Machine & Sequencer)
sidebar_position: 6
---

# P4-DRUMS — 16-Voice Analog/FM Drum Machine & 16-Step Sequencer

Located at `examples/p4-drums`, **P4-DRUMS** is a standalone Layer 1 SDK drum machine and step sequencer with **16 zero-sample analog/FM drum voices**, **4 switchable 16-step patterns (`A/B/C/D`)**, live pad overdub recording, and plug-and-play USB drum pad support for **M-VAVE SMC-PAD** and **Akai** pad controllers.

![P4-DRUMS 1280x720 HD 16-Pad Drum Machine](/img/synths/p4-drums-main.png)

## 16 Drum Voices (Mapped 1:1 to Pads 1–16 / GM Notes `36–51`)

| Pad | Label | Drum Voice | GM Note | Sound Character |
| :-: | :--- | :--- | :-: | :--- |
| 1 | `BD808` | **808 Sub Kick** | 36 | Deep pitch-swept sine sub kick with warm saturation |
| 2 | `BD909` | **909 Punch Kick** | 37 | Tight transient beater click + fast pitch drop |
| 3 | `SNARE` | **Analog Snare** | 38 | Dual-mode membrane body + bandpassed snare wires |
| 4 | `CLAP` | **808 Handclap** | 39 | 4-burst staggered bandpass handclap + tail |
| 5 | `RIM` | **Rimshot** | 40 | Resonant dual-band woodblock / rim click |
| 6 | `SNAP` | **Finger Snap** | 41 | Pre-tick + resonant bandpass snap pop |
| 7 | `CHH` | **Closed Hat** | 42 | 6-oscillator metallic closed hi-hat *(chokes OHH)* |
| 8 | `PEDHH` | **Pedal Hat** | 43 | Tight foot-chick hi-hat *(chokes OHH)* |
| 9 | `OHH` | **Open Hat** | 44 | Long metallic shimmer hi-hat |
| 10 | `LTOM` | **Low Tom** | 45 | Pitch-swept low analog floor tom |
| 11 | `MTOM` | **Mid Tom** | 46 | Pitch-swept mid analog rack tom |
| 12 | `HTOM` | **High Tom** | 47 | Pitch-swept high analog rack tom |
| 13 | `COWBL` | **808 Cowbell** | 48 | Classic 540 / 800 Hz dual-square bandpass cowbell |
| 14 | `CLAVE` | **Wood Clave** | 49 | Resonant high wooden clave ping |
| 15 | `SHAKR` | **Shaker** | 50 | Soft-attack high-passed maraca / shaker |
| 16 | `CRASH` | **Crash Cymbal** | 51 | Inharmonic 6-oscillator + filtered noise cymbal |

## Feature Highlights
- **16-Track × 16-Step Sequencer**: Sample-accurate Core 1 clock (`60–200 BPM`, `0–60% Swing`) with **4 factory patterns** (`A`: 808 Electro, `B`: 909 House, `C`: Breakbeat + Toms, `D`: Afro/Latin Perc). Tap any step to cycle `OFF → HIT → ACCENT → OFF`.
- **Live Pad Overdub (`REC`)**: Arm `REC` while playing to quantize and record live USB pad or touchscreen hits (with velocity) straight into the active pattern.
- **Per-Voice & Master Shaping**: Adjust **TUNE**, **DECAY**, **TONE**, **LEVEL**, and **MUTE** per drum, plus global **TEMPO**, **SWING**, and master **PUNCH** (warm soft-clipper).
- **USB Drum Pad Support (`p4_midi_surface`)**:
  - **M-VAVE SMC-PAD / SMC-PAD Pocket** (`0x4353:0x4B4D`) and **Akai MPK Mini Mk4** (`0x09E8:0x005D`) auto-connect with live RGB pad LED feedback, 8-knob control (`Tune`, `Decay`, `Tone`, `Level`, `BPM`, `Swing`, `Punch`, `Master`), and DAW transport buttons (`PLAY`, `STOP`, `REC`, `CLR TRK`, `PAT < / >`).
  - Automatic GM Note `36–51` fallback for **Akai MPD218**, **MPK Mini Mk2/Mk3**, and any class-compliant USB-MIDI drum pad controller.
- **Dual Display Support**: Native `1280×720` HD touchscreen UI (MPC-ordered 4×4 pads + 16-step strip + Global `SET` menu) and `240×240` WebUI virtual display.

## Build & Flash (ESP32-P4)
```bash
cd examples/p4-drums
idf.py -DIDF_TARGET=esp32p4 build flash
```

## Try in Your Browser (Local WASM Preview)
```bash
python3 tools/p4-wasm/build_wasm.py examples/p4-drums --serve
```
See **[Run Layer 1 Synths in Browser (WASM)](./wasm-web-preview)** for Emscripten setup and Web MIDI instructions.
