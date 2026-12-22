---
sidebar_position: 4
title: Stereo FX Rack (p4_fx.h)
---

# Reusable Stereo FX Rack (`p4_fx.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_fx.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_fx.h)  
**Source**: [`sdk/layer1/dsp/p4_fx.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_fx.c)

`p4_fx.h` provides six zero-allocation real-time audio effects designed for Core 1 `render_cb` execution on ESP32-P4, with subnormal flushing (`|x| < 1e-20f -> 0`) and `tanhf()` feedback stability.

---

## 1. Zero-Delay Feedback (ZDF) 4-Pole Moog Ladder Filter

Solves the 4-stage cascaded trapezoidal integrator feedback loop algebraically in closed form:
```text
g = tan(PI * cutoff_hz / Fs),   G = g / (1 + g),   k = 3.92 * reso
u = (tanh(x * drive) - k * (G^3*s0 + G^2*s1 + G*s2 + s3)) / (1 + k * G^4)
```

```c
void  p4_moog_init(p4_moog_ladder_t *f, float sample_rate);
void  p4_moog_set(p4_moog_ladder_t *f, float cutoff_hz, float reso, float drive);
float p4_moog_process(p4_moog_ladder_t *f, float x);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `f` | `p4_moog_ladder_t *` | Holds 4 integrator state variables `s[0..3]` and filter parameters (allocate one per channel for stereo). |
| `sample_rate` | `float` (`44100` or `48000`) | Used to pre-warp cutoff frequency via `tan(PI * fc / Fs)`. |
| `cutoff_hz` | `float` (`20 .. 0.42 * Fs`) | Clamped strictly below `0.42 * Fs` so `tan()` never approaches infinity near Nyquist. |
| `reso` | `float` (`0.0 .. 0.98`) | Feedback gain `k = 3.92 * reso`; `k = 4.0` is the exact theoretical self-oscillation threshold of a 4-pole ladder. |
| `drive` | `float` (`0.5 .. 5.0`) | Pre-filter `tanhf(x * drive)` saturation simulating analog transistor ladder warmth. |
| `x` | `float` | Input audio sample; returns 24 dB/oct lowpass sample. |

---

## 2. Cytomic / TPT Trapezoidal State-Variable Filter

```c
void  p4_svf_init(p4_cytomic_svf_t *f, float sample_rate);
void  p4_svf_set(p4_cytomic_svf_t *f, float cutoff_hz, float q);
float p4_svf_process(p4_cytomic_svf_t *f, float x, p4_svf_mode_t mode);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `cutoff_hz` | `float` (`20 .. 0.44 * Fs`) | Computes `g = tan(PI * fc / Fs)` and trapezoidal matrix coefficients `a1 = 1 / (1 + g*(g + k))`, `a2 = g*a1`, `a3 = g*a2`. |
| `q` | `float` (`0.5 .. 20.0`) | Quality factor (`k = 1 / q`); `0.707` is maximally flat Butterworth response; higher values narrow the resonant peak. |
| `mode` | `p4_svf_mode_t` | Selects `P4_SVF_LP` (`v2`), `P4_SVF_BP` (`v1`), `P4_SVF_HP` (`x - k*v1 - v2`), or `P4_SVF_NOTCH` (`x - k*v1`). |

---

## 3. 4-Tap Stereo BBD Chorus (`p4_chorus_t`)

```c
void p4_chorus_init(p4_chorus_t *c, float sample_rate);
void p4_chorus_set(p4_chorus_t *c, float rate_hz, float depth_ms, float mix);
void p4_chorus_process_block(p4_chorus_t *c, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `rate_hz` | `float` (`0.05 .. 8.0 Hz`) | Quadrature LFO (`sin` / `cos`) frequency modulating 4 linearly interpolated delay taps around a 10 ms center delay. |
| `depth_ms` | `float` (`0.2 .. 12.0 ms`) | Peak pitch-vibrato excursion; opposing phases on Left/Right create wide stereo ensemble motion. |
| `mix` | `float` (`0.0 .. 1.0`) | Wet/dry blend (`dry = 1 - mix * 0.5`). |
| `left`, `right`, `n` | `float *`, `float *`, `size_t` | In-place stereo buffers of length `n` frames. |

---

## 4. PSRAM Stereo Tape Delay (`p4_tape_delay_t`)

```c
bool p4_tape_delay_init(p4_tape_delay_t *d, float sample_rate, uint32_t max_ms);
void p4_tape_delay_set(p4_tape_delay_t *d, float delay_ms, float feedback, float mix, float flutter);
void p4_tape_delay_process_block(p4_tape_delay_t *d, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `max_ms` | `uint32_t` (`100 .. 4000 ms`) | Allocates `2 * (Fs * max_ms / 1000)` float32 samples in **32 MB PSRAM** (`4 s` = `1.5 MB`). |
| `delay_ms` | `float` (`10 .. max_ms`) | Left delay time; Right tap runs at `0.75 * delay_ms` with L↔R cross-feedback for classic ping-pong stereo echoes. |
| `feedback` | `float` (`0.0 .. 0.92`) | Cross-feedback regeneration passed through a 1-pole tape head lowpass (`alpha = 0.35`) and `tanhf()` saturation so echoes darken organically. |
| `mix` | `float` (`0.0 .. 1.0`) | Wet echo level blended with dry stereo signal. |
| `flutter` | `float` (`0.0 .. 1.0`) | Amplitude of 1.8 Hz sinusoidal tape wow/flutter (`±18` samples max). |

---

## 5. 4×4 Hadamard FDN Stereo Reverb (`p4_fdn_reverb_t`)

```c
bool p4_fdn_reverb_init(p4_fdn_reverb_t *r, float sample_rate);
void p4_fdn_reverb_set(p4_fdn_reverb_t *r, float decay, float damping, float mix);
void p4_fdn_reverb_process_block(p4_fdn_reverb_t *r, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `decay` | `float` (`0.05 .. 0.96`) | Feedback gain scaled by `0.5` to normalize the 4×4 orthogonal Hadamard matrix (`H * H^T = 4 * I`), guaranteeing energy-preserving tails across 4 prime PSRAM delay lines (`1601, 2111, 2657, 3313` samples). |
| `damping` | `float` (`0.0 .. 0.92`) | Per-line lowpass absorption (`lp_a = 1 - damping`) simulating air/wall high-frequency decay in real acoustic rooms. |
| `mix` | `float` (`0.0 .. 1.0`) | Wet reverb blend (`wet_l = (x0+x2)/2`, `wet_r = (x1+x3)/2`). |

---

## 6. Master Bus Compressor / Soft Limiter (`p4_compressor_t`)

```c
void p4_comp_init(p4_compressor_t *c, float sample_rate);
void p4_comp_set(p4_compressor_t *c, float threshold, float ratio, float attack_ms, float release_ms, float makeup);
void p4_comp_process_block(p4_compressor_t *c, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `threshold` | `float` (`0.05 .. 1.0`) | Linear amplitude level above which gain reduction engages. |
| `ratio` | `float` (`1.0 .. 20.0`) | Compression slope (`gain_red = pow(env / threshold, 1/ratio - 1)`). |
| `attack_ms`, `release_ms` | `float` (`0.5..`, `5.0..` ms) | Exponential detector coefficients `exp(-1 / (ms * 0.001 * Fs))` for stereo-linked peak envelope following. |
| `makeup` | `float` (`0.5 .. 4.0`) | Post-compression gain boost protected by final `tanhf()` soft ceiling. |

---

## 7. Buchla Wavefolder, Bitcrusher, 6-Stage Phaser & Stereo Flanger

```c
void p4_wavefolder_init(p4_wavefolder_t *wf);
void p4_wavefolder_set(p4_wavefolder_t *wf, float drive, float symmetry, float mix);
void p4_wavefolder_process_block(p4_wavefolder_t *wf, float *left, float *right, size_t n);

void p4_bitcrusher_init(p4_bitcrusher_t *bc);
void p4_bitcrusher_set(p4_bitcrusher_t *bc, float bits, uint16_t downsample, float mix);
void p4_bitcrusher_process_block(p4_bitcrusher_t *bc, float *left, float *right, size_t n);

void p4_phaser_init(p4_phaser_t *ph, float sample_rate);
void p4_phaser_set(p4_phaser_t *ph, float rate_hz, float depth, float feedback, float mix);
void p4_phaser_process_block(p4_phaser_t *ph, float *left, float *right, size_t n);

void p4_flanger_init(p4_flanger_t *fl, float sample_rate);
void p4_flanger_set(p4_flanger_t *fl, float rate_hz, float depth_ms, float feedback, float mix);
void p4_flanger_process_block(p4_flanger_t *fl, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `drive`, `symmetry` | `float` (`1..8`), `float` (`-0.5..+0.5`) | West-Coast sine wavefolding `sin((x + symmetry) * drive)`; non-zero `symmetry` introduces even-order harmonics alongside odd folds. |
| `bits`, `downsample` | `float` (`2..16`), `uint16_t` (`1..32`) | Quantizes amplitude to `2^(bits-1)` discrete steps and holds each sample for `downsample` frames for authentic 8-bit/12-bit aliasing grit. |
| `rate_hz`, `depth`, `feedback` | `float` | Drives quadrature L/R LFOs across 6 cascaded first-order all-pass notch stages (`a = (g-1)/(g+1)`) in `p4_phaser`, or sub-6 ms comb delay lines in `p4_flanger`. |
