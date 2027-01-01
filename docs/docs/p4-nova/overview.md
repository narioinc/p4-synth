---
sidebar_position: 1
title: P4-NOVA Default Synth Overview
---

# P4-NOVA — Flagship Layer 1 Groovebox & microSD Workstation

**P4-NOVA** (`firmware/p4-base/`) is the **default native Layer 1 firmware** shipped with P4-1 Synth. Built 100% on the Layer 1 SDK (`sdk/layer1`), it showcases what the 400 MHz dual-core ESP32-P4 + 32 MB PSRAM + microSD slot can do — competing directly with SLOOP 3 while adding PSRAM WAV sampling and lossless direct-to-SD stereo tape recording.

## 8-Track Polyphonic Groovebox Engines (128 Iconic Voices)

| Bank / Track | Engine | Polyphony | Synth Engine |
| :--- | :--- | :--- | :--- |
| **Bank A • Track 1** | **`VA-POLY`** | 8 voices | Dual PolyBLEP Saw/Square + Sub-Osc + Detune + Unconditionally Stable SVF Filter + ADSR (16 presets) |
| **Bank A • Track 2** | **`FM-4OP`** | 6 voices | 4-Operator DX-style FM (parallel/stack/metallic algorithms), feedback, mod envelope (16 presets) |
| **Bank A • Track 3** | **`SAMPLER`** | 6 voices | 15 built-in harmonic wavetables + Chromatic PSRAM WAV sampler (`/sdcard/samples/*.wav`) |
| **Bank A • Track 4** | **`DRUMS`** | 8 voices | Hybrid TR-808/909 analog DSP + `/sdcard/drums/*.wav` custom drum kits (16 kits) |
| **Bank B • Track 5** | **`ACID-303`** | Mono + Slide | Resonant TB-303 squelch bass with portamento glide, saw/square morph & diode overdrive (16 presets) |
| **Bank B • Track 6** | **`PLUCK-KS`** | 4 voices | Karplus-Strong physical-modeled plucked strings, harp, koto, clavinet & guitars (16 presets) |
| **Bank B • Track 7** | **`CHORD-PD`** | 4 voices | 1-finger polyphonic chord pad (Min7, Maj7, Sus4, Min9 voicings) with warm SVF filter (16 presets) |
| **Bank B • Track 8** | **`PERC-FM`** | 4 voices | Metallic 2-op FM percussion (conga, bongo, woodblock, cowbell, laser zap, tabla, 16 presets) |

## Sequencer, Performance & Master FX
- **4-Track × 16-Step Sequencer** with per-step gate Note-Off tracking, swing (`0–45%`), tempo (`60–200 BPM`), per-track mute, and pre-loaded 120 BPM factory groove.
- **`REC` Live Overdub**: Play your **Akai MPK Mini Mk4** or browser Web Piano while `REC` is lit to record notes directly into the active track's step pattern.
- **`GEN` Euclidean Pattern Generator**: One click generates fresh musical drum rhythms or C-minor pentatonic basslines/arps on the active track.
- **`ARP` Clock-Synced Arpeggiator**: Arpeggiates up to 8 held MIDI/Web keys in sync with the 16th-note clock.
- **Master PSRAM Stereo FX Bus**: BPM-synced Dotted-8th Stereo Ping-Pong Delay (soft-clipped feedback), 4-Comb/2-Allpass Stereo Schroeder Reverb, and Master Bus Drive (`tanhf`).

## 6-Page Native 1280×720 HD Touchscreen UI (with WebUI Fallback)
Switch pages instantly from the bottom tab bar (`1.MIX`, `2.SEQ`, `3.SYN`, `4.FX`, `5.SD`, `6.SET`) on the **Waveshare 7" DSI Touchscreen** or from the illuminated WebUI controls:

### 1. `MIX` — Live Stereo Oscilloscope, XY Kaoss Filter & 8-Track Mixer
![P4-NOVA MIX Page](/img/synths/p4-nova-mix.png)
- **Top Panel**: Real-time 2px stereo oscilloscope that doubles as an interactive **XY Kaoss Filter Pad** (`X` = Cutoff, `Y` = Resonance).
- **All 8 Track Mixer Strips (2×4 Grid)**: Simultaneous access to Bank A (`VA-POLY`, `FM-4OP`, `SAMPLER`, `DRUMS`) and Bank B (`ACID-303`, `PLUCK-KS`, `CHORD-PD`, `PERC-FM`) with live peak meters, touch volume faders, and `LIVE` / `MUTE` toggles.

### 2. `SEQ` — 8-Track × 16-Step Touch Sequencer (Bank A/B) & Euclidean Generator
![P4-NOVA SEQ Page](/img/synths/p4-nova-seq.png)
- Tap **`BANK A 1-4` / `BANK B 5-8`** to switch between the two 4-track banks while keeping giant touchable step pads and live amber/white playhead tracking.
- Tap **`GEN EUCLIDEAN PATTERN`** to instantly generate musical polyrhythmic drum patterns or C-minor pentatonic basslines/arps on the active track.

### 3. `SYN` — 128-Voice Preset Browser (Bank A/B), Interactive ADSR & SVF Filter
![P4-NOVA SYNTH Page](/img/synths/p4-nova-synth.png)
- Browse **16 cryptic synth voices per track** (128 total across all 8 tracks) with **`BANK A/B`** and **`< PREV` / `NEXT >`**.
- Drag directly inside the **ADSR Envelope** (`Decay × Sustain`) and **SVF Filter** (`Cutoff × Resonance`) curves, or sweep the 4 full-width touch sliders (`SHAPE`, `TIMBRE`, `CUTOFF`, `RESO`).

### 4. `FX` — 6-Slot Modular Synth FX Rack (48 Studio FX Algorithms)
![P4-NOVA FX Page](/img/synths/p4-nova-fx.png)
- **Live 6-Slot Signal Chain (`IN ──► [01] ──► [02] ──► [03] ──► [04] ──► [05] ──► [06] ──► OUT`)**: Any slot can be individually added (`ACTIVE`) or bypassed (`BYPASS`, zero CPU overhead) by tapping its card.
- **8 Synth-Tailored Algorithms per Slot (48 Total)** selectable from the 2×4 inspector grid:
  1. **Filter / Pitch**: `AUTO-WAH`, `RESO SVF`, `SUB OCTAVE`, `HPF SWEEP`, `FORMANT`, `COMB RESO`, `STEP FLT`, `PITCH SHFT`
  2. **Dynamics**: `OPTO COMP`, `PUMP DUCK`, `TRANSIENT`, `OTT CRUSH`, `NOISE GATE`, `BRICK LIM`, `LO-FI COMP`, `STEREO WID`
  3. **Gain**: `TAPE WARM`, `TUBE DIST`, `SYNTH FUZZ`, `BITCRUSH`, `WAVEFOLD`, `ACID CLIP`, `RECTIFIER`, `SCREAMER`
  4. **Modulation**: `JUNO CHOR`, `JET FLANG`, `PHASER 6S`, `RING MOD`, `AUTO-PAN`, `ROTARY`, `VIBRATO`, `TRANCE GT`
  5. **Delay**: `PING-PONG`, `TAPE ECHO`, `DUB SLAP`, `MULTI-TAP`, `REVERSE`, `PITCH DLY`, `LO-FI DLY`, `FREEZE DLY`
  6. **Reverb**: `HALL`, `SHIMMER`, `CLOUD`, `PLATE`, `DARK CAVE`, `SPRING`, `GATED REV`, `BLACKHOLE`
- **Hardware-Aligned 4-Encoder Control**: When on the `FX` page, the 4 bottom EC11 encoders (`ENC 1`–`ENC 4`) directly drive the 4 live parameters of the selected FX slot (matching the 4 cards directly above them on the 7" touchscreen).

## P4-One Physical Hardware Mapping (10× EC11 + 2× Slide Faders)
- **Interrupt-Driven EC11 Encoders** (`p4_panel_hw`, zero idle I²C polling via `MCP1 IA → GPIO 2` and `MCP2 IA → GPIO 3`):
  - **ENC 1–4 (Bottom Row)**: Filter Cutoff, Resonance, Shape, Timbre — or **FX Slot Params 1–4** when on the `FX` page.
  - **ENC 5–10 (Left 2×3 Matrix)**: Track Select (`1`–`8`), Voice/Preset Select, BPM (`60`–`200`), Active Track Volume, Delay Mix, Reverb Mix.
- **Dual 92 mm Slide Faders**: **Fader 1 (`GPIO 21`)** = Master Volume, **Fader 2 (`GPIO 22`)** = Master Drive / Saturation.

### 5. `SD` — microSD Studio, Direct-to-SD Tape Recorder & 8 Project Slots
![P4-NOVA SD Page](/img/synths/p4-nova-sd.png)
- Displays live FAT32 free capacity and loaded `/samples/` + `/drums/` WAV counts.
- **Direct-to-SD Tape Recorder**: One tap starts/stops lossless **48 kHz 16-bit Stereo WAV** recording to `/sdcard/recordings/jam_XXX.wav` with zero audio xruns.
- **8-Slot Song Manager**: Select `SLOT 1`–`SLOT 8` and tap **`SAVE TO SD`** or **`LOAD FROM SD`** to persist complete 4-track projects.

### 6. `SET` — Global Settings (NVS), Software Reboot, OTA Switcher & Telemetry
![P4-NOVA SETTINGS Page](/img/synths/p4-nova-set.png)
- Persistent NVS sliders for **Screen Brightness**, **Master Volume**, **Output Gain Boost**, and **Global Swing**, plus **`SPK PA`**, **`LINK` (Ableton Link)**, **`SAVE CFG`**, **`PANIC`**, and **`REBOOT`** (clean software reset).
- **Installed Synths (Tap to Boot)**: Switch wirelessly between all 3 OTA firmware slots (`ota_0`, `ota_1`, `ota_2`) right from the touchscreen, alongside live **`p4_profiler`** DSP CPU, PSRAM, and USB-MIDI telemetry.

## Innovative microSD Card Workflow
Insert any FAT32 microSD card into the board's TF slot (SDMMC Slot 0):
- **Auto-Scaffolded Folders**: `/samples/`, `/drums/`, `/projects/`, `/recordings/`.
- **Direct-to-SD Stereo Tape Recorder (`TAPE SD`)**: Press `TAPE SD` to record your live jam in **lossless 48 kHz 16-bit Stereo WAV** directly to `/sdcard/recordings/jam_001.wav` with **0 audio xruns**.
- **8-Slot Song Save/Load (`SD SLOT`, `SAVE SD`, `LOAD SD`)**: Persists complete 4-track songs (patches, patterns, BPM, swing, FX) to `/sdcard/projects/slot_1.p4p .. slot_8.p4p`.
- **Custom WAVs**: Drop 16-bit PCM `.wav` files into `/samples/` or `/drums/` and reboot to play them chromatically from 32 MB PSRAM.
