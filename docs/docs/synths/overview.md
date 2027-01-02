---
sidebar_position: 1
title: Default Synths Overview
---

# Default & Reference Synths (`examples/`)

Every synthesizer under [`examples/`](https://github.com/narioinc/p4-synth/tree/main/examples) is a complete, standalone **Layer 1 SDK** firmware ready to compile and flash into any of the **3 OTA slots** (`ota_0`, `ota_1`, `ota_2`) on your Waveshare ESP32-P4-WIFI6-DEV-KIT.

| Synth | Folder | Role | Synthesis Engine | Highlights |
| :--- | :--- | :--- | :--- | :--- |
| **[P4-NOVA](../p4-nova/overview)** | `examples/p4-nova/` (`firmware/p4-base/`) | **Flagship Default** | 8-Track Groovebox (VA-Poly, FM-4Op, Sampler, Drums, Acid-303, Pluck-KS, Chord-Pad, Perc-FM) | 128 synth voices, 2-bank 16-step Euclidean Sequencer, **6-Slot / 48-Algorithm Modular FX Rack**, Direct-to-SD Tape Recorder, IRQ 10× EC11 + 2× Faders, 6-page 1280×720 Touch UI |
| **[P4-CHOP](./p4-chop)** | `examples/p4-chop/` | Sample Workstation | Transient/Grid-16 Slicer + WSOLA Time-Stretch + Live Bus Resampler | 4 factory loops + `/sdcard/samples/*.wav`, touch waveform scrubbing, labeled 4×4 MPC pads, Stutter/Tape-Stop/Ping-Pong FX, M-VAVE SMC-PAD support |
| **[P4-DRUMS](./p4-drums)** | `examples/p4-drums/` | Drum Machine & Sequencer | 16-Voice Zero-Sample Analog/FM Drum Engine | 16 drum types (808/909/hats w/ choke/toms/perc), 4× 16-step patterns, live pad overdub `REC`, M-VAVE SMC-PAD & Akai USB drum pad support w/ RGB feedback |
| **[P4-PRISM](./p4-prism)** | `examples/p4-prism/` | Flagship Wavetable Workstation | Dual Live-Editable Wavetable (`OSC A` + `OSC B` + `Sub`, up to `7×` Unison) | 3D Isometric Cascade, Freehand & Parametric Section Wave Editor w/ 6-Stage Guardrails, `H1..H32` FFT Harmonic Painter, 10 Warps + Cross-Osc FM, Spectral Morph Fill, SD `.wav` Export |
| **[P4-STRATA](./p4-guitarsynth)** | `examples/p4-guitarsynth/` | Live Guitar Synth Workstation | 56-Engine Direct-Audio Guitar Synth + 16-Voice Backing Drum Machine | USB Audio Class 1.0/2.0 Host input (`48 kHz` dry guitar, zero MIDI pickup), 7 color-coded banks (`ANALOG`/`FILTER`/`PITCH`/`MOD/FX`/`CHIP`/`AMBIENT`/`INDUST`), Touch Rotary Knobs, Studio Tape Delay + FDN Reverb, Global Stereo `FREEZE`, 16×16 Drum Sequencer |
| **[P4-Granular Pro](./p4-granular)** | `examples/p4-granular/` | Flagship Granular Synth | 32-Grain, 6-Voice Polyphonic Stereo PSRAM Cloud | 6 windows + tilt, 8-scale pitch quantizer + shimmer, 8 built-in stereo sources + `/sdcard/samples/*.wav`, 8-slice stepper, `SEED CLOUD`, 2 LFOs, SVF, Juno Chorus, Ping-Pong Delay, Hall/Shimmer/Cloud Reverb, 4-page 1280×720 HD UI + 10× EC11 + 2× Faders |
| **[P4-FM8](./p4-fm8)** | `examples/p4-fm8/` | Reference Synth | 6-Voice × 8-Operator (48-Op) Polyphonic DX/FM | 4 classic FM topologies, 240×240 operator diagram, Touch XY Mod-Index & Feedback pad |
| **[P4-STUDIO](./p4-studio)** | `examples/p4-studio/` | Advanced DSP Showcase | Wavetable + Karplus-Strong + 16-Mode Modal + 16-Band Vocoder | Full FX Rack (Moog/Chorus/Tape/FDN/Comp), Mod Matrix + MPE, PSRAM Looper, 64-Band PIE FFT Spectrum |
| **[P4-Groovebox](./p4-groovebox)** | `examples/p4-groovebox/` | Reference Groovebox | 8-Voice 808/909 Drums + Multi-Zone `.sfz`/Rhodes Sampler | Polyrhythmic Euclidean `E(k,16)` grid, microtonal tunings, Wavefolder/Phaser/Shimmer/Convolution IR, Direct-to-SD WAV Recorder |

---

## Visual Showcase

### [P4-NOVA](../p4-nova/overview) — Flagship 8-Track Groovebox (1280×720 Native HD Touch)
![P4-NOVA Mixer & Oscilloscope](/img/synths/p4-nova-mix.png)
*Live stereo oscilloscope / XY Kaoss Filter pad, all 8 color-coded tracks visible simultaneously, 6-page touchscreen navigation (`MIX`, `SEQ`, `SYN`, `FX`, `SD`, `SET`), vector-art splash screen, and mandatory multi-slot OTA switcher.*

### [P4-CHOP](./p4-chop) — Sample Slicer, WSOLA Time-Stretch & Resampler (1280×720 Native HD Touch)
![P4-CHOP Sample Workstation](/img/synths/p4-chop-main.png)
*Touch-scrubbable RGB565 waveform with slice markers, labeled 4×4 MPC pad grid (`S01`–`S16`), independent WSOLA stretch & pitch, live stutter/tape-stop FX, `< SMP` / `SMP >` selector, and optional M-VAVE SMC-PAD controller.*

### [P4-PRISM](./p4-prism) • [P4-STRATA](./p4-guitarsynth) • [P4-DRUMS](./p4-drums) • [P4-Granular Pro](./p4-granular)

| **P4-PRISM** — Dual 3D Wavetable Workstation | **P4-STRATA** — 56-Engine Live Guitar Synth |
| :---: | :---: |
| ![P4-PRISM](/img/synths/p4-prism-main.png) | ![P4-STRATA](/img/synths/p4-guitarsynth-main.png) |
| Dual 3D isometric wavetable cascades (`OSC A/B`) + Wave Lab + 14-key touch keyboard | Direct UAC 1.0/2.0 USB guitar input (zero MIDI pickup) + 56 engines + 16×16 drum sequencer |

| **P4-DRUMS** — 16-Voice Drum Machine & Sequencer | **P4-Granular Pro** — 32-Grain Polyphonic Cloud |
| :---: | :---: |
| ![P4-DRUMS](/img/synths/p4-drums-main.png) | ![P4-Granular Pro](/img/synths/p4-granular-main.png) |
| 16 analog/FM drum voices, 4× 16-step patterns & M-VAVE SMC-PAD RGB feedback | Live 256-bin PSRAM waveform, 32 stereo grains, 6 windows, 8 scales & 4-page HD UI |

### [P4-FM8](./p4-fm8) • [P4-STUDIO](./p4-studio) • [P4-Groovebox](./p4-groovebox)

| **P4-FM8** — 48-Operator Polyphonic FM | **P4-STUDIO** — 4-Engine DSP + 64-Band FFT |
| :---: | :---: |
| ![P4-FM8](/img/synths/p4-fm8-main.png) | ![P4-STUDIO](/img/synths/p4-studio-main.png) |
| 8-operator block diagram (`OP1–OP2` carriers, `OP3–OP8` modulators) | Real-time 64-band PIE FFT spectrum + 4 touch sliders (`MORPH`/`CUTOF`/`RESO`/`REV`) |

| **P4-Groovebox** — 808 + Sampler + Euclidean Grid | **P4-NOVA FX** — 6-Slot / 48-Algorithm Modular FX Rack |
| :---: | :---: |
| ![P4-Groovebox](/img/synths/p4-groovebox-main.png) | ![P4-NOVA FX Rack](/img/synths/p4-nova-fx.png) |
| 4-track × 16-step Euclidean rhythm grid (`BD`/`SD`/`HH`/`EP`) + microtonal tunings | 6-slot modular synth FX rack (48 algorithms) with hardware-aligned `ENC 1–4` macro cards |

### Vintage-Inspired Poly & Semi-Modular Synths (`examples/`)

| **P4-PATCH26** — 4-Voice Semi-Modular Patchbay | **P4-DISCIPLE5** — 5-Voice Poly Analog |
| :---: | :---: |
| ![P4-PATCH26](/img/synths/p4-patch26-main.png) | ![P4-DISCIPLE5](/img/synths/p4-disciple5-main.png) |
| Interactive draggable patch cords across 12 classic semi-modular synth blocks | Classic 5-voice dual-VCO polyphonic analog synth with Poly-Mod & unison |

| **P4-HERA106** — 6-Voice DCO + Sub + BBD Chorus | **P4-MARS8** — 8-Voice Dual-Layer Analog |
| :---: | :---: |
| ![P4-HERA106](/img/synths/p4-hera106-main.png) | ![P4-MARS8](/img/synths/p4-mars8-main.png) |
| Iconic 6-voice DCO poly with HPF, lush stereo BBD chorus & tactile fader bank | 8-voice dual-layer polyphonic synth with cross-mod & split/dual voice modes |

| **P4-ORION** — 8-Voice Dual-Osc Poly & Arpeggiator | **P4-STRATA DRUMS** — 16×16 Backing Drum Grid |
| :---: | :---: |
| ![P4-ORION](/img/synths/p4-orion-main.png) | ![P4-STRATA DRUMS](/img/synths/p4-guitarsynth-drums.png) |
| Warm 8-voice polyphonic analog with stereo voice panning & arpeggiator | 16-voice × 16-step guitar backing drum sequencer with 7 genre-matched kits |

---

## Multi-Slot Coexistence (Zero USB Cable Needed)

Because the 16 MB SPI Flash is partitioned into **3 × 3 MB OTA slots**, you can keep all three synths installed simultaneously and flip between them from `http://p4-synth.local` → **Synths** → **Boot** (the browser automatically refreshes into the new synth once reboot completes):

```bash
# Slot 0 (Flagship Default): P4-NOVA
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# Slot 1 (Wireless OTA): P4-FM8
curl -X POST --data-binary @dist/p4-fm8.bin "http://p4-synth.local/api/ota/p4?slot=1&boot=0"

# Slot 2 (Wireless OTA): P4-Granular
curl -X POST --data-binary @dist/p4-granular.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=0"
```

Want to build your own synth to join `examples/`? Run:
```bash
python3 tools/p4-new/p4_new.py my-new-synth
```
