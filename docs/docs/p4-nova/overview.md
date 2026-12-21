---
sidebar_position: 1
title: P4-NOVA Default Synth Overview
---

# P4-NOVA — Flagship Layer 1 Groovebox & microSD Workstation

**P4-NOVA** (`firmware/p4-base/`) is the **default native Layer 1 firmware** shipped with P4-1 Synth. Built 100% on the Layer 1 SDK (`sdk/layer1`), it showcases what the 400 MHz dual-core ESP32-P4 + 32 MB PSRAM + microSD slot can do — competing directly with SLOOP 3 while adding PSRAM WAV sampling and lossless direct-to-SD stereo tape recording.

## 4-Track Polyphonic Groovebox Engines

| Track | Engine | Polyphony | Sound Architecture |
| :--- | :--- | :--- | :--- |
| **Track 1** | **`VA-POLY`** | 8 voices | Dual PolyBLEP Saw/Square + Sub-Osc + Detune + Unconditionally Stable SVF Filter + ADSR |
| **Track 2** | **`FM-4OP`** | 6 voices | 4-Operator DX-style FM (4 algorithms: E-Piano, Bell, FM Bass, Brass/Pad), feedback, mod envelope |
| **Track 3** | **`SAMPLER`** | 6 voices | Chromatic PSRAM WAV sampler (`/sdcard/samples/*.wav`, root C4) + built-in Cmin9 harmonic wavetable fallback |
| **Track 4** | **`DRUMS`** | 8 voices | Hybrid TR-808/909 analog DSP + `/sdcard/drums/*.wav` custom drum one-shots (Kick, Snare, CH, OH, Clap, Tom, Rim, Crash) |

## Sequencer, Performance & Master FX
- **4-Track × 16-Step Sequencer** with per-step gate Note-Off tracking, swing (`0–45%`), tempo (`60–200 BPM`), per-track mute, and pre-loaded 120 BPM factory groove.
- **`REC` Live Overdub**: Play your **Akai MPK Mini Mk4** or browser Web Piano while `REC` is lit to record notes directly into the active track's step pattern.
- **`GEN` Euclidean Pattern Generator**: One click generates fresh musical drum rhythms or C-minor pentatonic basslines/arps on the active track.
- **`ARP` Clock-Synced Arpeggiator**: Arpeggiates up to 8 held MIDI/Web keys in sync with the 16th-note clock.
- **Master PSRAM Stereo FX Bus**: BPM-synced Dotted-8th Stereo Ping-Pong Delay (soft-clipped feedback), 4-Comb/2-Allpass Stereo Schroeder Reverb, and Master Bus Drive (`tanhf`).

## 5-Page 240×240 Virtual Display UI
Switch pages with the illuminated Web UI page buttons (`MIX`, `SEQ`, `SYNTH`, `FX`, `SD CARD`):
1. **`MIX`**: Real-time stereo oscilloscope waveform + 4 color-coded track mixer bars & live peak meters.
2. **`SEQ`**: Visual 4-track × 16-step grid with moving playhead cursor.
3. **`SYNTH`**: Live ADSR envelope curve + SVF filter frequency response graph + parameter bars + active WAV filename.
4. **`FX`**: Delay Mix, Delay Feedback, Reverb, and Master Drive meters.
5. **`SD CARD`**: Mounted microSD capacity, loaded WAV/drum counts, Live Tape Recorder elapsed timer, and 8-slot Project Save/Load browser.

## Innovative microSD Card Workflow
Insert any FAT32 microSD card into the board's TF slot (SDMMC Slot 0):
- **Auto-Scaffolded Folders**: `/samples/`, `/drums/`, `/projects/`, `/recordings/`.
- **Direct-to-SD Stereo Tape Recorder (`TAPE SD`)**: Press `TAPE SD` to record your live jam in **lossless 48 kHz 16-bit Stereo WAV** directly to `/sdcard/recordings/jam_001.wav` with **0 audio xruns**.
- **8-Slot Song Save/Load (`SD SLOT`, `SAVE SD`, `LOAD SD`)**: Persists complete 4-track songs (patches, patterns, BPM, swing, FX) to `/sdcard/projects/slot_1.p4p .. slot_8.p4p`.
- **Custom WAVs**: Drop 16-bit PCM `.wav` files into `/samples/` or `/drums/` and reboot to play them chromatically from 32 MB PSRAM.
