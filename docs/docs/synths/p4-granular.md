---
sidebar_position: 2
title: P4-Granular Pro (32-Grain Polyphonic Cloud)
---

# P4-Granular Pro — 32-Grain Polyphonic Stereo Granular Synthesizer

**Source**: [`examples/p4-granular/main/`](https://github.com/narioinc/p4-synth/tree/main/examples/p4-granular/main) (`main.c`, `gran_engine.c`, `gran_ui.c`)

**P4-Granular Pro** is a flagship polyphonic stereo granular synthesizer built on the upgraded **Layer 1 SDK (`p4_granular.h`)**. It combines a **32-grain, 6-voice polyphonic stereo PSRAM cloud engine**, **8 built-in stereo sound sources**, **microSD `/sdcard/samples/*.wav` playback**, **2 multi-wave LFOs**, a **stereo SVF + Juno chorus + ping-pong delay + Hall/Shimmer/Cloud reverb** chain, and a **4-page 1280×720 HD touchscreen UI** with full **10× EC11 encoder & dual slide fader** hardware control.

---

## DSP Architecture (Core 1, 48 kHz)

1. **32-Grain Stereo PSRAM Cloud & 6-Voice Polyphony (`p4_granular_poly_t`)**:
   - Streams directly from an **8-second stereo `int16_t` PSRAM buffer** (`48 kHz`, linear fractional interpolation) with up to **32 simultaneous overlapping stereo grains**.
   - Full **6-voice polyphonic MIDI** (`p4_granular_poly_note_on/off`) with per-voice **ADSR amp envelopes** and oldest-voice stealing, plus a latching **`HOLD` Drone** mode for hands-free ambient beds.
   - **6 Window Envelopes** (`HANN`, `TUKEY`, `TRI`, `EXP`, `GAUSS`, `REV-EXP`) with continuous asymmetric **`WIN TILT`** (`5%..95%`) morphing from sharp plucks to reversed swells.
   - **8-Scale Harmonic Pitch Quantizer** (`OFF`, `CHROM`, `OCT`, `5THS`, `mPENT`, `MAJOR`, `DORIAN`, `LYDIAN`) + **`OCTAVE SHIMMER`** (`±12 st` harmonic spray) + per-grain **`REVERSE`** probability.
   - **Micro-Looping & Auto-Scan**: 8-slice loop stepper (`SLICE 1/8..8/8`), `FULL LOOP` reset, variable-rate **`AUTO-SCAN`** playhead (`-2.0× .. +2.0×`), and **`FREEZE`** cloud latch.
2. **8 Built-In Stereo Sources + microSD `/sdcard/samples` Library**:
   - Synthesizes 8 rich stereo PSRAM source beds on-board: **`CELESTIAL PAD`**, **`GLASS BELLS`**, **`TAPE STRINGS`**, **`ANALOG BRASS`**, **`VOCAL CHOIR`**, **`CRYSTAL HARP`**, **`CINEMA DRONE`**, and **`WARM RHODES`**.
   - Automatically scans **`/sdcard/samples/`** for up to **24 custom `.wav` files** (loaded into stereo PSRAM on demand with instant 256-bin waveform peak extraction).
   - **`SEED CLOUD`** musical randomizer generates fresh playable granular textures in one tap.
3. **Sub-Oscillator, Modulation & Studio Space Chain**:
   - **Sub-Oscillator Anchor** (`SUB-OSC`) adds a warm fundamental octave-down sine below the cloud.
   - **2 Multi-Wave LFOs** (`SINE`, `TRI`, `SAW`, `S&H`) independently routable to 7 targets (`POS`, `SIZE`, `DENS`, `SPRAY`, `PITCH`, `CUTOFF`, `REV%`).
   - **Stereo SVF Filter** (`LP 12dB` / `BP 12dB` / `HP 12dB`) → **Juno Dual-Voice Stereo Chorus** → **PSRAM Stereo Ping-Pong Delay** → **PSRAM Stereo Reverb** (`HALL`, `SHIMMER`, `CLOUD`) → soft-clipping mastering stage.

---

## 4-Page Native 1280×720 HD UI & Hardware Controls

| **Page 1 — `CLOUD` (Waveform + 32 Grains)** | **Page 2 — `GRAIN` (6 Windows + 8 Scales)** |
| :---: | :---: |
| ![P4-Granular Pro CLOUD Page](/img/synths/p4-granular-main.png) | ![P4-Granular Pro GRAIN Page](/img/synths/p4-granular-grain.png) |

| **Page 3 — `MOD` (Stereo SVF + ADSR + 2 LFOs)** | **Page 4 — `SRC & FX` (8 Sources + SD WAVs + Space)** |
| :---: | :---: |
| ![P4-Granular Pro MOD Page](/img/synths/p4-granular-mod.png) | ![P4-Granular Pro SRC & FX Page](/img/synths/p4-granular-srcfx.png) |

Switch pages from the top header bar (**`CLOUD`**, **`GRAIN`**, **`MOD`**, **`SRC & FX`**), or tap **`SET`** for the shared Layer 1 Settings & Multi-Slot OTA Launcher:

| Page | Touchscreen Controls | Bottom `ENC 1–4` Hardware Strip |
| :--- | :--- | :--- |
| **`CLOUD`** | Giant `1240×392` live 256-bin waveform + loop brackets + cyan playhead + **32 floating grain particles** (drag X = `POS`, Y = `SPRAY`), plus **`HOLD`**, **`FREEZE`**, **`SLICE 1/8`**, **`FULL LOOP`**, **`SEED CLOUD`**, **`NEXT SRC >`** | `ENC 1` Position • `ENC 2` Grain Size • `ENC 3` Density • `ENC 4` Spray |
| **`GRAIN`** | 6 Window Shape pills (`HANN`..`REV-EXP`), 8 Pitch Quantizer Scale pills (`OFF`..`LYDIAN`), sliders for `OCTAVE SHIMMER`, `STEREO SPREAD`, `AUTO-SCAN`, `SUB-OSC` | `ENC 1` Pitch (`±24 st`) • `ENC 2` Pitch Jitter • `ENC 3` Window Tilt • `ENC 4` Reverse % |
| **`MOD`** | Stereo SVF Mode pills (`LP`/`BP`/`HP`), Amp `ATTACK`/`DECAY`/`SUSTAIN`/`RELEASE` sliders, `LFO 1` & `LFO 2` Wave/Target/Rate/Depth cards | `ENC 1` Cutoff • `ENC 2` Resonance • `ENC 3` LFO1 Rate • `ENC 4` LFO1 Depth |
| **`SRC & FX`** | 8 Built-In Stereo Sources grid, paginated `/sdcard/samples` WAV browser + `RESCAN`, Reverb Mode (`HALL`/`SHIMMER`/`CLOUD`), `DELAY TIME`, `DELAY FB`, `OUTPUT GAIN`, `MASTER VOL` | `ENC 1` Chorus • `ENC 2` Delay Mix • `ENC 3` Reverb Size • `ENC 4` Reverb Mix |

### P4-One Physical Hardware Mapping (10× EC11 + 2× Slide Faders)
- **Bottom 4 Encoders (`ENC 1`–`ENC 4`)**: Context-aware — automatically match the 4 live macro cards at the bottom of the active page (rotation-only; all 4 cards are also touch-draggable).
- **Left 2×3 Matrix (`ENC 5`–`ENC 10`)**: Always-on global performance controls regardless of active page:
  - `ENC 5` **Position** • `ENC 6` **Grain Size** • `ENC 7` **Filter Cutoff** • `ENC 8` **Resonance** • `ENC 9` **Delay Mix** • `ENC 10` **Reverb Mix**
- **Dual 92 mm Slide Faders**:
  - **Fader 1 (`GPIO 21` / ADC Ch 5)**: **Master Volume**
  - **Fader 2 (`GPIO 22` / ADC Ch 6)**: **Grain Cloud Position** (tactile live scrubbing!)

---

## Generating & Uploading the 8 Companion WAV Samples

A zero-dependency Python generator ([`scripts/gen_granular_samples.py`](https://github.com/narioinc/p4-synth/blob/main/scripts/gen_granular_samples.py)) creates **8 seamless-loop 48 kHz 16-bit WAV files** (`01_celestial_choir.wav` through `08_warm_rhodes.wav`) and can upload them straight to `/sdcard/samples/` over USB serial (no SD card ejection needed):

```bash
# Generate locally into dist/granular_samples/
python3 scripts/gen_granular_samples.py

# Generate + upload all 8 WAVs directly to /sdcard/samples/ over USB
python3 scripts/gen_granular_samples.py --upload
```

Or download **`p4-granular-samples-wav.zip`** from the GitHub Release and unzip into `/sdcard/samples/`.

---

## Build & Flash

```bash
cd examples/p4-granular
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 2 (ota_2) and boot immediately
curl -X POST --data-binary @build/p4_granular.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"
```
