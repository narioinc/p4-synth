---
sidebar_position: 4
title: P4-STUDIO (All-in-One Advanced DSP)
---

# P4-STUDIO — All-in-One Advanced Layer 1 DSP Showcase

**Source**: [`examples/p4-studio/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-studio/main/main.c)

**P4-STUDIO** integrates **all 6 advanced Layer 1 DSP modules** simultaneously into one playable workstation on the Waveshare ESP32-P4-WIFI6-DEV-KIT:

1. **4 Switchable Sound Engines** (tap the top header or turn **Engine**):
   - **`WAVETABLE`**: 6-voice MPE morphing wavetable (`p4_wavetable.h`) with Bend/Fold warp.
   - **`KARPLUS`**: 6-voice Karplus-Strong plucked string (`p4_physmod.h`).
   - **`MODAL-16`**: 16-mode parallel resonator (`p4_physmod.h`) sweeping harmonic marimba → metallic bell.
   - **`VOCODER`**: 16-band channel vocoder (`p4_spectral.h`) driven by live ES8311 Line-In / Mic (`GPIO11`).
2. **Full Stereo FX Rack (`p4_fx.h`)**: ZDF 4-Pole Moog Ladder → 4-Tap BBD Chorus → PSRAM Tape Delay → 4×4 Hadamard FDN Reverb → Master Bus Compressor.
3. **16-Slot Modulation Matrix & MPE (`p4_modmatrix.h`)**: LFO1 + Touch X/Y routed live to Morph and Moog Cutoff.
4. **PSRAM Stereo Audio Looper (`p4_looper.h`)**: `LOOP REC`, `UNDO`, `REV` (reverse playback), and `CLEAR` with live LED feedback.
5. **Live 64-Band PIE FFT Spectrum Analyzer (`p4_spectral.h`)**: Real-time frequency bars rendered on the 240×240 display.

## Build & Flash

```bash
cd examples/p4-studio
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 2 (ota_2) and boot immediately
curl -X POST --data-binary @build/p4_studio.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"
```
