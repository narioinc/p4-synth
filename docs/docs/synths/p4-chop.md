---
title: P4-CHOP (Sample Slicer & Time-Stretch)
sidebar_position: 5
---

# P4-CHOP — Sample Slicer, WSOLA Time-Stretch & Resampling Workstation

Located at `examples/p4-chop`, **P4-CHOP** is a dedicated Layer 1 showcase synth inspired by the **SP-404**, **Octatrack**, and **MPC** workflow. It demonstrates all 6 Layer 1 sample-manipulation SDK modules on both the **7" Waveshare DSI Touchscreen** and the **WebUI**.

![P4-CHOP Native 1280x720 Touchscreen UI](/img/synths/p4-chop-main.png)

## Feature Walkthrough (On-Screen Highlights)
- **Top Transport & Slicing Bar (`PLAY LOOP` • `AUTO SLICE` • `GRID 16` • `RESAMPLE`)**: Start/stop the WSOLA time-stretched loop, auto-detect transients (`p4_slicer`), divide into 16 equal chops, or arm **SP-404-style internal bus resampling (`p4_resample`)** to bounce live chops + FX back into PSRAM and auto-slice the result.
- **Interactive Waveform & Touch Scrubbing (`p4_wav_peaks` + `p4_loop_fx`)**: Cached 60 FPS RGB565 waveform with amber slice markers, highlighted active slice region, and red playhead — drag your finger directly across the waveform to scrub/scratch audio with vinyl inertia.
- **Labeled 4×4 MPC Touch Pad Grid (`S01`–`S16`)**: Play up to 16 slices with MPC choke groups (unassigned pads dim to `---` when `AUTO SLICE` detects fewer than 16 transients; tap `GRID 16` to fill all 16).
- **Independent WSOLA Time-Stretch & Pitch (`p4_timestretch`)**: Drag **WSOLA STRETCH (`0.5× .. 2.0×`)**, **INDEP PITCH (`-12 .. +12 st`)**, and **SLICE SENS (`0–100%`)** independently in real time.
- **Live Performance FX Row (`p4_loop_fx`)**: BPM-synced **STUT 1/8**, **STUT 1/16**, **TAPE STP** brake, and **PNG-PNG** (ping-pong) loop.
- **Destructive Sample Editing Row (`p4_sample_edit`)**: One-tap **REVERSE**, **NORMALZ** (DC remove + peak normalize), **XFADE LP** (click-free crossfade loop stitch), and **RELOAD** (revert to source sample).
- **Live Sample Selector (`< SMP` / `SMP >`)**: Cycles through **4 built-in 120 BPM factory loops** (`FAC: BREAK+CHORD`, `FAC: ACID 303`, `FAC: LOFI RHODES`, `FAC: FM PERC+808`) plus all **16-bit PCM WAVs in `/sdcard/samples/`** (up to 16 loaded into PSRAM at boot).
- **Optional USB-MIDI Pad Controller (`p4_midi_surface`)**: Plug in an **M-VAVE SMC-PAD** (`VID 0x4353 : PID 0x4B4D`, shown in the top-right status badge) — or Akai MPK Mini Mk4 / Arturia MiniLab 3 / Novation Launchkey — to play all 16 slices on physical RGB pads, tweak WSOLA Stretch / Pitch / Sensitivity / Master Volume / Stutter on the 8× 360° encoders, flip samples with Bank `<`/`>`, and control Play / Tape-Stop / Resample / Auto-Slice / Ping-Pong from the DAW transport buttons. Works seamlessly with or without a controller connected.

## Build & Flash
```bash
cd examples/p4-chop
idf.py -DIDF_TARGET=esp32p4 build flash
```
