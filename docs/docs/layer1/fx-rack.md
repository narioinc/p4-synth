---
sidebar_position: 4
title: Stereo FX Rack (p4_fx.h)
---

# Reusable Stereo FX Rack (`p4_fx.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_fx.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_fx.h)  
**Source**: [`sdk/layer1/dsp/p4_fx.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_fx.c)

`p4_fx.h` provides six studio-grade, zero-allocation real-time audio effects designed for Core 1 `render_cb` execution on ESP32-P4, with denormal flushing (`|x| < 1e-20f -> 0`) and `tanhf()` feedback stability.

---

## 1. Zero-Delay Feedback (ZDF) 4-Pole Moog Ladder Filter

Solves the 4-stage cascaded trapezoidal integrator feedback loop algebraically in closed form:
```text
g = tan(PI * cutoff_hz / Fs),   G = g / (1 + g),   k = 3.92 * reso
u = (tanh(x * drive) - k * (G^3*s0 + G^2*s1 + G*s2 + s3)) / (1 + k * G^4)
```

| Function & Parameters | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `p4_moog_init(f, sample_rate)` | `p4_moog_ladder_t *`, `float` | Resets all 4 integrator states and stores `Fs`. |
| `p4_moog_set(f, cutoff_hz, reso, drive)` | `cutoff_hz` (`20..0.42*Fs`), `reso` (`0..0.98`), `drive` (`0.5..5.0`) | Clamps cutoff below Nyquist so `tan()` never diverges; `reso` near `0.95` produces smooth analog self-oscillation; `drive` saturates input harmonics via `tanhf()`. |
| `p4_moog_process(f, x)` | `float x` → `float` | Returns 24 dB/oct lowpass output sample. |

---

## 2. Cytomic / TPT Trapezoidal State-Variable Filter

Unconditionally stable 12 dB/oct filter delivering simultaneous `P4_SVF_LP`, `P4_SVF_BP`, `P4_SVF_HP`, and `P4_SVF_NOTCH` outputs.

| Function & Parameters | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `p4_svf_set(f, cutoff_hz, q)` | `cutoff_hz` (`20..0.44*Fs`), `q` (`0.5..20.0`) | Computes `g = tan(PI * fc / Fs)`, `k = 1 / q`, and trapezoidal coefficients `a1, a2, a3` with zero frequency warping instability. |
| `p4_svf_process(f, x, mode)` | `float x`, `p4_svf_mode_t` | Executes one TPT tick and returns the requested filter tap. |

---

## 3. 4-Tap Stereo BBD Chorus (`p4_chorus_t`)
Quadrature LFO (`sin` / `cos`) modulates 4 linearly interpolated taps around a 10 ms center delay across Left and Right channels.
- `p4_chorus_set(c, rate_hz, depth_ms, mix)`: `rate_hz` (`0.05..8.0 Hz`), `depth_ms` (`0.2..12.0 ms`), `mix` (`0..1`).
- `p4_chorus_process_block(c, left, right, n)`: In-place stereo block processing.

---

## 4. PSRAM Stereo Tape Delay (`p4_tape_delay_t`)
Allocates up to 4 seconds of stereo delay lines in **32 MB PSRAM**, adds sinusoidal wow/flutter pitch modulation, 1-pole tape head lowpass darkening, ping-pong L/R cross-feedback (`0.75x` right offset), and `tanhf()` tape saturation.
- `p4_tape_delay_init(d, sample_rate, max_ms)`
- `p4_tape_delay_set(d, delay_ms, feedback, mix, flutter)`
- `p4_tape_delay_process_block(d, left, right, n)`

---

## 5. 4×4 Hadamard FDN Stereo Reverb (`p4_fdn_reverb_t`)
Four mutually prime PSRAM delay lines (`1601`, `2111`, `2657`, `3313` samples) mixed through a normalized **4×4 Hadamard orthogonal matrix** (`× 0.5`) with per-line high-frequency damping lowpass filters for dense, metallic-free stereo tails.
- `p4_fdn_reverb_init(r, sample_rate)`
- `p4_fdn_reverb_set(r, decay, damping, mix)` (`decay` `0.05..0.96`, `damping` `0..0.92`, `mix` `0..1`)
- `p4_fdn_reverb_process_block(r, left, right, n)`

---

## 6. Master Bus Compressor / Soft Limiter (`p4_compressor_t`)
Peak-linked stereo envelope follower with exponential attack/release (`exp(-1 / (ms * 0.001 * Fs))`), gain reduction `pow(env / threshold, 1/ratio - 1)`, makeup gain, and `tanhf()` ceiling protection.
- `p4_comp_set(c, threshold, ratio, attack_ms, release_ms, makeup)`
- `p4_comp_process_block(c, left, right, n)`
