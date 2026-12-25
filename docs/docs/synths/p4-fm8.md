---
sidebar_position: 3
title: P4-FM8 (8-Operator Poly FM)
---

# P4-FM8 — 6-Voice × 8-Operator Polyphonic FM Synth

**Source**: [`examples/p4-fm8/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-fm8/main/main.c)

**P4-FM8** showcases the 400 MHz ESP32-P4's floating-point headroom by running **48 simultaneous sine phase-modulation operators** (6 polyphonic voices × 8 operators per voice) at **48 kHz / 1.33 ms DMA blocks** with zero xruns.

---

## FM Topologies (4 Selectable Algorithms)

| Algo | Name | Routing Topology | Sonic Character |
| :--- | :--- | :--- | :--- |
| `0` | **DUAL-STACK** | `OP8(fb) → OP7 → OP6 → OP5 → OP4 → OP3 → OP1(L)` + `OP6 → OP2(R)` | Classic DX Electric Piano, glass bells, chimes |
| `1` | **3MOD+PAR** | `(OP3 + OP4 + OP8(fb)) → OP1(L)`, `(OP5 + OP6 + OP7) → OP2(R)` | Lush stereo FM pads, warm brass, choir |
| `2` | **8-SERIAL** | `OP8(fb) → OP7 → OP6 → OP5 → OP4 → OP3 → OP2 → OP1` | Aggressive metallic textures, growl bass, sci-fi FX |
| `3` | **ADDITIVE** | 8 harmonic sine partials with subtle `OP8(fb)` shimmer split across L/R | Drawbar organ, pipe organ, shimmering harmonic pads |

- Each operator reads from a 1024-sample sine lookup table (`fast_sin`) with bitmask wrap (`& 1023`).
- `OP8` includes self-feedback (`o7 = fast_sin(phase[7] + fb_prev * fb)`), smoothly morphing from pure sine to sawtooth-like harmonics and chaotic noise at high feedback.
- A dedicated decaying modulation envelope (`mod_env`) shapes bright pluck transients that settle into warm sustains.

---

## Control Map (Web UI & MIDI CC)

| Control ID | Label | Group | Widget | MIDI CC | Parameter Range |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `0` | **Algo** | FM Core | Knob | `CC 70` | Selects FM Topology `0..3` |
| `1` | **Index** | FM Core | Knob | `CC 74` | Global FM modulation depth (`0..2.2 rad`) |
| `2` | **Ratio** | FM Core | Knob | `CC 71` | Harmonic ratio multiplier (`0.5x .. 3.5x` in `0.5` steps) |
| `3` | **Feedback** | FM Core | Knob | `CC 1` | `OP8` self-feedback intensity (`0..0.55`) |
| `4` | **Detune** | FM Core | Knob | `CC 94` | Stereo operator spread detune |
| `5` | **Attack** | Envelope | Knob | `CC 73` | Amp attack time (`1 ms .. 500 ms`) |
| `6` | **Decay** | Envelope | Knob | `CC 75` | Modulator envelope decay time (`10 ms .. 1.0 s`) |
| `7` | **Release** | Envelope | Knob | `CC 72` | Amp release tail (`5 ms .. 1.0 s`) |
| `8` | **Master** | Master | Slider | `CC 7` | ES8311 DAC volume + master output gain |

---

## Interactive 240×240 Display & Touch XY Pad

![P4-FM8 8-Operator FM Display](/img/synths/p4-fm8-main.png)

- **Header (`P4-FM8` • Active Topology)**: Shows the active FM algorithm (`DUAL-STACK`, `3MOD+PAR`, `8-SERIAL`, `ADDITIVE`) — tap the top header (`y < 30`) to cycle topologies instantly.
- **8-Operator Block Diagram (`OP1–OP8`)**: Color-codes carriers (`OP1–OP2` in green) and modulators (`OP3–OP8` in cyan); drag anywhere across the operator grid (`y >= 30`) as an XY performance pad (`X` = **Index**, `Y` = **Feedback**).
- **Live Parameter Footer**: Tracks real-time `IDX` (Modulation Index), `FB` (`OP8` self-feedback), and `DET` (stereo detune spread).

---

## Build & Flash

```bash
cd examples/p4-fm8
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 1 (ota_1) and boot immediately
curl -X POST --data-binary @build/p4_fm8.bin "http://p4-synth.local/api/ota/p4?slot=1&boot=1"
```
