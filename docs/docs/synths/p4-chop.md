---
title: P4-CHOP (Sample Slicer & Time-Stretch)
sidebar_position: 5
---

# P4-CHOP — Sample Slicer, WSOLA Time-Stretch & Resampling Workstation

Located at `examples/p4-chop`, **P4-CHOP** is a dedicated Layer 1 showcase synth inspired by the **SP-404**, **Octatrack**, and **MPC** workflow. It demonstrates all 6 Layer 1 sample-manipulation SDK modules on both the **7" Waveshare DSI Touchscreen** and the **WebUI**.

## Features
- **Instant Factory Break + microSD WAVs**: Synthesizes a 120 BPM drum break + Cm9 chord stab loop in PSRAM on boot (works with no SD card) and automatically loads `/sdcard/samples/*.wav` when inserted.
- **Auto Transient & Grid-16 Slicing (`p4_slicer`)**: Tap **AUTO SLICE** to detect rhythmic onsets with zero-crossing snap, or **GRID 16** for equal chops; play all 16 slices on the **4×4 Touch Pad Grid** or via USB-MIDI with MPC choke groups.
- **Independent WSOLA Time-Stretch & Pitch (`p4_timestretch`)**: Drag **WSOLA STRETCH (`0.5× .. 2.0×`)** and **INDEP PITCH (`-12 .. +12 st`)** independently in real time.
- **Interactive Waveform & Touch Scrubbing (`p4_wav_peaks` + `p4_loop_fx`)**: Drag your finger directly across the waveform display to scrub/scratch audio with vinyl inertia.
- **Live Performance FX (`p4_loop_fx`)**: BPM-synced **STUT 1/8**, **STUT 1/16**, **TAPE STOP** brake, and **PING-PONG** loop.
- **Destructive Sample Editing (`p4_sample_edit`)**: One-tap **REVERSE**, **NORMALIZE**, and **XFADE LOOP** stitching.
- **Internal Bus Resampling (`p4_resample`)**: Tap **RESAMPLE** to bounce your live chops + stutter + tape-stop back into PSRAM and automatically re-slice the result.
- **Optional USB-MIDI Pad Controller (`p4_midi_surface`)**: Plug in an **M-VAVE SMC-PAD** (`VID 0x4353 : PID 0x4B4D`) — or Akai MPK Mini Mk4 / Arturia MiniLab 3 / Novation Launchkey — to play all 16 slices on physical RGB pads, tweak WSOLA Stretch / Pitch / Sensitivity / Master Volume / Stutter on the 8× 360° encoders, and control Play / Tape-Stop / Resample / Auto-Slice / Ping-Pong from the DAW transport buttons. Works seamlessly with or without a controller connected.

## Build & Flash
```bash
cd examples/p4-chop
idf.py -DIDF_TARGET=esp32p4 build flash
```
