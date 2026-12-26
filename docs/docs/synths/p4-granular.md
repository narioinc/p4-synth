---
sidebar_position: 2
title: P4-Granular (PSRAM Cloud Synth)
---

# P4-Granular — 16-Grain PSRAM Cloud Synth

**Source**: [`examples/p4-granular/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-granular/main/main.c)

**P4-Granular** is a stereo granular cloud & ambient pad synthesizer built directly on the **Layer 1 SDK**. It demonstrates how the ESP32-P4's **32 MB PSRAM**, **microSD WAV loader (`p4_sdcard.h`)**, and **Touch XY input (`p4_touch.h`)** work together in ~320 lines of readable C.

---

## DSP Architecture & Mathematics

1. **PSRAM Grain Source Buffer**:
   - At boot, `try_load_sd_grain_sample()` scans `/sdcard/samples` via `p4_sd_scan_wav_dir()` and loads the first 16-bit PCM WAV file directly into PSRAM as normalized float32 (`[-1.0, +1.0]`).
   - If no microSD card or WAV file is present, `build_default_cloud_buffer()` synthesizes a 4-second (`192,000` frames) evolving Cmaj9 → Fmaj7 harmonic pad in PSRAM.
2. **16 Simultaneous Hann-Windowed Stereo Grains**:
   - Each grain reads from the PSRAM source buffer with linear fractional interpolation (`p0 + frac * (p1 - p0)`), multiplied by a 256-point precomputed **Hann window** (`0.5 * (1 - cos(2*pi*i/(N-1)))`) to guarantee click-free overlaps.
   - Grain length spans `20 ms .. 320 ms` (`960 .. 15,360` frames @ 48 kHz), density spans `4 .. 48 grains/sec`, and each grain gets an independent stereo constant-power pan (`cos(pan*pi/2)`, `sin(pan*pi/2)`).
   - Pitch tracks the latest MIDI note relative to Middle C (`ratio = 2^((note - 60) / 12) * 2^(pitch_semi / 12)`).
3. **Natural Release & Stereo Reverb Tail**:
   - Pressing a key spawns a grain immediately for zero-latency attack. Releasing a key or toggling **HOLD** off stops *new* grains from spawning while every active grain finishes its natural Hann fade-out into a cross-coupled stereo feedback reverb (`2411` / `2909` sample delay lines in PSRAM, `0.72` feedback, `tanhf()` soft-limited).

---

## Control Map (Web UI & MIDI CC)

| Control ID | Label | Group | Widget | MIDI CC | Parameter Range |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0` | **Pos** | Cloud | Knob | `CC 1` | Scan start position (`0..100%` of PSRAM buffer) |
| `1` | **Size** | Cloud | Knob | `CC 72` | Grain window duration (`20 ms .. 320 ms`) |
| `2` | **Density** | Cloud | Knob | `CC 73` | Grain spawn rate (`4 .. 48 grains/sec`) |
| `3` | **Spray** | Cloud | Knob | `CC 75` | Random start-position jitter (`±20%` of buffer) |
| `4` | **Pitch** | Tone | Knob | `CC 70` | Cloud transposition (`-12 .. +12` semitones) |
| `5` | **Cutoff** | Tone | Knob | `CC 74` | One-pole stereo lowpass filter |
| `6` | **Reverb** | Tone | Knob | `CC 91` | Stereo feedback reverb wet mix |
| `7` | **HOLD** | Perf | Switch | `CC 64` | Latching drone/sustain mode (illuminated LED) |
| `8` | **Master** | Perf | Slider | `CC 7` | ES8311 DAC volume + master output gain |

---

## Native 1280×720 HD Touchscreen UI (with 240×240 WebUI Fallback)

![P4-Granular 1280x720 HD Grain Cloud Display](/img/synths/p4-granular-main.png)

- **Top Bar (`P4-GRANULAR` • Live Telemetry • `HOLD: DRONE ON` • `REBOOT`)**: Toggle ambient drone mode or trigger a clean software reboot directly from the touchscreen.
- **Left `746×620` Grain Cloud XY Scrubber**: Draws the full PSRAM waveform, glowing cyan scanhead (`POS`), and all 16 active violet/amber stereo grain particles — drag anywhere inside to sweep **`POS (X) × DENSITY (Y)`** live.
- **Right 7 Touch Sliders**: Direct finger control over **`GRAIN SIZE`**, **`SPRAY JITTER`**, **`PITCH SHIFT`**, **`LP CUTOFF`**, **`STEREO REVERB`**, **`GAIN BOOST`**, and **`MASTER VOL`**.

---

## Build & Flash

```bash
cd examples/p4-granular
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 2 (ota_2) and boot immediately
curl -X POST --data-binary @build/p4_granular.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"
```
