---
sidebar_position: 5
title: P4-GROOVEBOX (808 + Sampler + Euclid)
---

# P4-GROOVEBOX — 808 Drums, Sampler, Euclidean Sequencer & WAV Recorder

**Source**: [`examples/p4-groovebox/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-groovebox/main/main.c)

**P4-GROOVEBOX** is a standalone groovebox & multi-sampled instrument showcase running Layer 1 SDK synthesis, sequencing, and FX modules simultaneously on the ESP32-P4:

- **8-Voice Analog 808/909 Drum Machine** (`p4_drums.h`) — zero-sample synthesized Kick, Snare, Clap, Closed/Open Hi-Hat (with authentic choke), Tom, Rimshot, and Cowbell.
- **Multi-Zone PSRAM Sampler** (`p4_sampler.h`) — ships with a 4-zone synthesized Rhodes Electric Piano in PSRAM and automatically loads `/sdcard/instruments/default.sfz` if present on microSD.
- **8-Track Polyrhythmic Euclidean P-Lock Sequencer** (`p4_sequencer.h`) — sweeps Euclidean pulse density `E(k, 16)` live from a single knob with 16th-note swing and a live 4-track step-grid Virtual Display.
- **Microtonal Tuning Selector** (`p4_tuning.h`) — switch between 12-TET, 5-Limit Just Intonation, Pythagorean, 22-Shruti Indian Raga, 24-TET Arabic Maqam, and Bohlen-Pierce.
- **Master FX Chain** — Buchla Wavefolder (`p4_fx.h`) → 6-Stage All-Pass Phaser (`p4_fx.h`) → +1 Octave Shimmer Pitch-Shifter (`p4_pitch.h`) → Partitioned PIE FFT Convolution Reverb (`p4_convolver.h`: Spring Tank, Studio Room, 4×12 Cab).
- **Direct-to-SD Stereo WAV Recorder** (`p4_recorder.h`) — toggle `REC WAV` to capture your live jam straight to `/sdcard/recordings/take_XXX.wav` with zero audio dropouts.

## Native 1280×720 HD Touchscreen UI (with 240×240 WebUI Fallback)

![P4-GROOVEBOX 1280x720 HD Euclidean Sequencer](/img/synths/p4-groovebox-main.png)

- **Top Bar (`P4-GROOVEBOX` • `PLAY/STOP` • `REC WAV` • `TUNE` • `REBOOT`)**: Start/stop the sequencer, record lossless 48 kHz stereo WAV straight to microSD, cycle microtonal tunings (`12-TET`, `Just`, `22-Shruti`, etc.), or reboot.
- **4-Track × 16-Step Touch Sequencer Grid (`BD` • `SD` • `HH` • `EP`)**: 64 large touchable step pads with live playhead tracking across Kick, Snare, Hi-Hat, and Rhodes/SFZ Electric Piano.
- **Bottom 2×4 Touch Sliders**: Live finger control over **`BPM`**, **`SWING`**, **`EUCLID K`**, **`WAVEFOLD`**, **`PHASER`**, **`SHIMMER`**, **`CONV IR`**, and **`MASTER`**.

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
