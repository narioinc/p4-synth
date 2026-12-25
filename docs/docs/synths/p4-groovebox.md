---
sidebar_position: 5
title: P4-GROOVEBOX (808 + Sampler + Euclid)
---

# P4-GROOVEBOX — 808 Drums, Sampler, Euclidean Sequencer & WAV Recorder

**Source**: [`examples/p4-groovebox/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-groovebox/main/main.c)

**P4-GROOVEBOX** is a standalone groovebox & multi-sampled instrument showcase demonstrating all Phase 11 Layer 1 SDK modules running simultaneously on the ESP32-P4:

- **8-Voice Analog 808/909 Drum Machine** (`p4_drums.h`) — zero-sample synthesized Kick, Snare, Clap, Closed/Open Hi-Hat (with authentic choke), Tom, Rimshot, and Cowbell.
- **Multi-Zone PSRAM Sampler** (`p4_sampler.h`) — ships with a 4-zone synthesized Rhodes Electric Piano in PSRAM and automatically loads `/sdcard/instruments/default.sfz` if present on microSD.
- **8-Track Polyrhythmic Euclidean P-Lock Sequencer** (`p4_sequencer.h`) — sweeps Euclidean pulse density `E(k, 16)` live from a single knob with 16th-note swing and a live 4-track step-grid Virtual Display.
- **Microtonal Tuning Selector** (`p4_tuning.h`) — switch between 12-TET, 5-Limit Just Intonation, Pythagorean, 22-Shruti Indian Raga, 24-TET Arabic Maqam, and Bohlen-Pierce.
- **Master FX Chain** — Buchla Wavefolder (`p4_fx.h`) → 6-Stage All-Pass Phaser (`p4_fx.h`) → +1 Octave Shimmer Pitch-Shifter (`p4_pitch.h`) → Partitioned PIE FFT Convolution Reverb (`p4_convolver.h`: Spring Tank, Studio Room, 4×12 Cab).
- **Direct-to-SD Stereo WAV Recorder** (`p4_recorder.h`) — toggle `REC WAV` to capture your live jam straight to `/sdcard/recordings/take_XXX.wav` with zero audio dropouts.

## Live 240×240 Euclidean Step-Grid Display

![P4-GROOVEBOX 4-Track Euclidean Grid](/img/synths/p4-groovebox-main.png)

- **Header (`P4-GROOVEBOX` • Live BPM)**: Displays current tempo (`60–200 BPM`) synced to the 8-track polyrhythmic sequencer.
- **4-Track × 16-Step Euclidean Grid (`BD` • `SD` • `HH` • `EP`)**: Active Euclidean hits light up in green while the live amber playhead steps across Kick (`BD`), Snare (`SD`), Hi-Hat (`HH`), and Rhodes/SFZ Electric Piano (`EP`).
- **Status Footer**: Shows live Euclidean pulse density (`E(k,16)`) + active microtonal tuning (`12-TET`, `Just Intonation`, `22-Shruti`, etc.), switching to red `REC 00.0s` while capturing lossless stereo WAV to microSD.

## Controller Surface Mapping

Works out of the box with **Akai MPK Mini Mk4**, **Arturia MiniLab 3**, **Novation Launchkey Mk3/Mk4**, and **KORG nanoKONTROL2**:

| Hardware Control | Function |
| :--- | :--- |
| **Knobs 1–8** | `BPM`, `Swing`, `Euclid K`, `Wavefold`, `Phaser`, `Shimmer`, `Conv IR Mix`, `Gain` |
| **Pads 1–8** | Direct live finger-drumming of Kick, Snare, Clap, CHH, OHH, Tom, Rimshot, Cowbell |
| **Keyboard Keys** | Play the 12-voice Rhodes / `.sfz` Multi-Zone Sampler polyphonically |
| **Transport PLAY / REC** | Start/Stop Euclidean Sequencer • Start/Stop Direct-to-SD WAV Recorder |

## Build & Flash

```bash
cd examples/p4-groovebox
idf.py -DIDF_TARGET=esp32p4 build
```

Upload `build/p4_groovebox.bin` wirelessly to any OTA slot (`ota_0`, `ota_1`, or `ota_2`) from **`http://p4-synth.local`** → **Synths**.
