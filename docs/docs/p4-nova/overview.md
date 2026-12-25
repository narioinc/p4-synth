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

## 6-Page Native 1280×720 HD Touchscreen UI (with WebUI Fallback)
Switch pages instantly from the bottom tab bar (`1.MIX`, `2.SEQ`, `3.SYN`, `4.FX`, `5.SD`, `6.SET`) on the **Waveshare 7" DSI Touchscreen** or from the illuminated WebUI controls:

### 1. `MIX` — Live Stereo Oscilloscope, XY Kaoss Filter & 4-Track Mixer
![P4-NOVA MIX Page](/img/synths/p4-nova-mix.png)
- **Top Panel**: Real-time 2px stereo oscilloscope that doubles as an interactive **XY Kaoss Filter Pad** (`X` = Cutoff, `Y` = Resonance).
- **Mixer Strips**: 4 color-coded tracks (`VA-POLY`, `FM-4OP`, `SAMPLER`, `DRUMS`) with live peak overlays, touchable volume faders, active voice names, and `LIVE` / `MUTE` toggles.

### 2. `SEQ` — 4-Track × 16-Step Touch Sequencer & Euclidean Generator
![P4-NOVA SEQ Page](/img/synths/p4-nova-seq.png)
- Tap any of the **64 giant step pads** to toggle notes directly on screen while the amber/white playhead tracks the live groove.
- Tap **`GEN EUCLIDEAN PATTERN`** to instantly generate musical polyrhythmic drum patterns or C-minor pentatonic basslines/arps on the active track.

### 3. `SYN` — 64-Voice Preset Browser, Interactive ADSR & SVF Filter
![P4-NOVA SYNTH Page](/img/synths/p4-nova-synth.png)
- Browse **16 cryptic synth voices per track** (64 total across VA-Poly, 4-Op FM, Sampler, and Drums) with **`< PREV` / `NEXT >`**.
- Drag directly inside the **ADSR Envelope** (`Decay × Sustain`) and **SVF Filter** (`Cutoff × Resonance`) curves, or sweep the 4 full-width touch sliders (`SHAPE`, `TIMBRE`, `CUTOFF`, `RESO`).

### 4. `FX` — Master FX Bus, Granular Cloud & 2D X/Y Patch Morph
![P4-NOVA FX Page](/img/synths/p4-nova-fx.png)
- Left column: **Delay Mix**, **Delay Feedback**, **Reverb**, **Master Drive**, **Granular Cloud**, and **Sidechain Duck** touch sliders.
- Right column: Interactive **2D X/Y Patch Morph Pad** (`p4_preset_morph`) blending 4 corner timbres in real time, plus **`GRANULAR CLOUD FREEZE`** and **`GRANULAR PITCH`** (`-12 .. +12 st`).

### 5. `SD` — microSD Studio, Direct-to-SD Tape Recorder & 8 Project Slots
![P4-NOVA SD Page](/img/synths/p4-nova-sd.png)
- Displays live FAT32 free capacity and loaded `/samples/` + `/drums/` WAV counts.
- **Direct-to-SD Tape Recorder**: One tap starts/stops lossless **48 kHz 16-bit Stereo WAV** recording to `/sdcard/recordings/jam_XXX.wav` with zero audio xruns.
- **8-Slot Song Manager**: Select `SLOT 1`–`SLOT 8` and tap **`SAVE TO SD`** or **`LOAD FROM SD`** to persist complete 4-track projects.

### 6. `SET` — Global Settings (NVS), Multi-Slot OTA Switcher & Profiler Telemetry
![P4-NOVA SETTINGS Page](/img/synths/p4-nova-set.png)
- Persistent NVS sliders for **Screen Brightness**, **Master Volume**, **Output Gain Boost**, and **Global Swing**, plus **`SPK PA`**, **`LINK` (Ableton Link)**, **`SAVE DEFAULTS`**, and **`MIDI PANIC`**.
- **Installed Synths (Tap to Boot)**: Switch wirelessly between all 3 OTA firmware slots (`ota_0`, `ota_1`, `ota_2`) right from the touchscreen, alongside live **`p4_profiler`** DSP CPU, PSRAM, and USB-MIDI telemetry.

## Innovative microSD Card Workflow
Insert any FAT32 microSD card into the board's TF slot (SDMMC Slot 0):
- **Auto-Scaffolded Folders**: `/samples/`, `/drums/`, `/projects/`, `/recordings/`.
- **Direct-to-SD Stereo Tape Recorder (`TAPE SD`)**: Press `TAPE SD` to record your live jam in **lossless 48 kHz 16-bit Stereo WAV** directly to `/sdcard/recordings/jam_001.wav` with **0 audio xruns**.
- **8-Slot Song Save/Load (`SD SLOT`, `SAVE SD`, `LOAD SD`)**: Persists complete 4-track songs (patches, patterns, BPM, swing, FX) to `/sdcard/projects/slot_1.p4p .. slot_8.p4p`.
- **Custom WAVs**: Drop 16-bit PCM `.wav` files into `/samples/` or `/drums/` and reboot to play them chromatically from 32 MB PSRAM.
