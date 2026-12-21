---
sidebar_position: 5
title: Advanced Synthesis, Spectral & Looper
---

# Advanced Synthesis, Spectral & Looper Modules

Five optional, zero-conflict Layer 1 DSP headers leveraging the **400 MHz ESP32-P4 + 128-bit PIE SIMD + 32 MB PSRAM**.

---

## 1. Morphing Wavetable Oscillator (`p4_wavetable.h`)

**Header**: [`p4_wavetable.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wavetable.h) • **Source**: [`p4_wavetable.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_wavetable.c)

```c
bool  p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank);
bool  p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path);
void  p4_wt_bank_free(p4_wavetable_bank_t *bank);
void  p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate);
float p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `bank` | `p4_wavetable_bank_t *` | Owns `num_frames * 2048` float32 samples in **32 MB PSRAM** (Serum/Vital format, `2048 = 2^11` enables 1-cycle `& 2047` phase wrap). |
| `wav_path` | `const char *` (e.g. `"/sdcard/samples"`) | Loads a 16-bit PCM multi-frame `.wav` wavetable from microSD (`num_frames = total_frames / 2048`, up to 256 frames). |
| `osc` | `p4_wt_osc_t *` | Per-voice state (`phase`, `morph` `0..1`, `warp` `0..1`, `warp_mode`: `NONE / BEND / SYNC / FOLD`). |
| `freq_hz` | `float` | Computes `dphi = clamp(freq_hz / sr, 0, 0.45)`, applies non-linear phase warp (`BEND` asymmetric piecewise stretch, `SYNC` `1..6x` phase multiply, or `FOLD` `sin(out * (1 + 4.5*warp))`), and bilinearly interpolates across adjacent frames `f0..f1`. |

---

## 2. Physical Modeling (`p4_physmod.h`)

**Header**: [`p4_physmod.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_physmod.h) • **Source**: [`p4_physmod.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_physmod.c)

### Karplus-Strong Plucked String (`p4_karplus_t`)
```c
void  p4_ks_init(p4_karplus_t *ks, float sample_rate);
void  p4_ks_pluck(p4_karplus_t *ks, float freq_hz, float velocity, float brightness, float damping);
float p4_ks_process(p4_karplus_t *ks);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `freq_hz` | `float` (`50 .. 0.25 * Fs`) | Sets delay waveguide length `L = Fs / freq_hz` (`8..1023` samples), matching fundamental standing-wave period of a plucked string. |
| `velocity` | `float` (`0.0 .. 1.0`) | Scales initial filtered white-noise burst injected into the waveguide (simulates pick/finger pluck energy). |
| `brightness` | `float` (`0.1 .. 0.95`) | Controls loop averaging lowpass (`avg = brightness*cur + (1-brightness)*prev`) — lower values mimic warm nylon strings, higher values mimic bright steel strings. |
| `damping` | `float` (`0.0 .. 1.0`) | Maps to loop decay multiplier `0.960 .. 0.9992`, governing sustain length without energy runaway. |

### 16-Mode Parallel Modal Resonator (`p4_modal_bank_t`)
```c
void  p4_modal_init(p4_modal_bank_t *m, float sample_rate);
void  p4_modal_tune(p4_modal_bank_t *m, float base_freq_hz, float structure, float brightness, float damping);
float p4_modal_process(p4_modal_bank_t *m, float exciter);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `base_freq_hz` | `float` | Fundamental mode frequency `f0`; modes above `0.44 * Fs` are automatically muted to prevent aliasing. |
| `structure` | `float` (`0.0 .. 1.0`) | Interpolates 16 modal frequency ratios from harmonic (`1, 2, 3, 4...` strings/pipes) to inharmonic (`1, 2, 2.76, 4.07, 5.40...` metallic bells/plates). |
| `brightness` | `float` (`0.05 .. 1.0`) | Shapes high-mode amplitude tilt `pow(brightness, mode * 0.15)` and high-mode decay rate. |
| `damping` | `float` (`0.05 .. 1.0`) | Sets pole radius `r` (`0.9500 .. 0.9996`) in 2-pole damped resonators `a1 = 2*r*cos(w)`, `a2 = -r^2`. |
| `exciter` | `float` | Impulse, mallet noise, or live ES8311 line-in sample exciting all 16 resonant modes simultaneously. |

---

## 3. 16-Band Channel Vocoder & PIE FFT Spectrum (`p4_spectral.h`)

**Header**: [`p4_spectral.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_spectral.h) • **Source**: [`p4_spectral.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_spectral.c)

```c
void p4_vocoder_init(p4_vocoder_t *v, float sample_rate);
void p4_vocoder_set(p4_vocoder_t *v, float attack_ms, float release_ms, float q, float gain);
void p4_vocoder_process_block(p4_vocoder_t *v, const float *modulator, const float *carrier, float *out, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `attack_ms`, `release_ms` | `float` | Per-band envelope follower speeds tracking speech formants on `modulator`. |
| `q` | `float` (`1.5 .. 14.0`) | Bandpass selectivity across 16 log-spaced Cytomic SVF pairs (`120 Hz .. 7200 Hz`, `fc = 120 * 60^(b/15)`). |
| `gain` | `float` (`0.5 .. 10.0`) | Makeup gain before final `tanhf()` limiter (compensates for narrow bandpass energy split). |
| `modulator`, `carrier`, `out`, `n` | `const float *`, `float *`, `size_t` | Modulator (e.g. `p4_audio_in_left()` mic/line-in) imprints its 16-band spectral envelope onto `carrier` (synth chords). |

```c
void p4_spectrum_init(p4_spectrum_t *s);
void p4_spectrum_push_block(p4_spectrum_t *s, const float *mono_in, size_t n);
void p4_spectrum_compute(p4_spectrum_t *s);
void p4_spectrum_draw(const p4_spectrum_t *s, int x, int y, int w, int h, uint16_t bar_color, uint16_t bg_color);
```
| Parameter | Type & Range | DSP / Logical Need |
| :--- | :--- | :--- |
| `mono_in`, `n` | `const float *`, `size_t` | Lock-free Core 1 capture into a 256-sample ring buffer (`p4_spectrum_compute()` runs Hann-windowed ESP-DSP PIE `dsps_fft2r_fc32` on Core 0 and maps 128 positive bins into 64 dB-scaled bars `-60 dB .. -5 dB`). |
| `x, y, w, h`, `bar_color`, `bg_color` | `int`, `uint16_t` | Draws all 64 smoothed frequency bars directly into `p4_display`. |

---

## 4. 16-Slot Modulation Matrix & MPE Allocator (`p4_modmatrix.h`)

**Header**: [`p4_modmatrix.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_modmatrix.h) • **Source**: [`p4_modmatrix.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_modmatrix.c)

```c
void  p4_mod_set_slot(p4_mod_matrix_t *m, uint8_t slot_idx, p4_mod_src_t src, uint8_t dst_id, float depth);
void  p4_mod_set_source(p4_mod_matrix_t *m, p4_mod_src_t src, float value);
void  p4_mod_process(p4_mod_matrix_t *m);
float p4_mod_get_dest(const p4_mod_matrix_t *m, uint8_t dst_id, float base_val);
```
| Parameter | Type & Range | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `slot_idx`, `src`, `dst_id`, `depth` | `0..15`, `p4_mod_src_t`, `0..15`, `-1..+1` | Routes bipolar modulation `dst_offset[dst_id] += src_val[src] * depth`; `p4_mod_get_dest()` returns `clamp(base_val + dst_offset[dst_id], 0.0, 1.0)`. |

```c
void  p4_mpe_init(p4_mpe_alloc_t *a, uint8_t num_voices, float bend_range_semi);
int   p4_mpe_handle_event(p4_mpe_alloc_t *a, const p4_event_t *ev);
float p4_mpe_voice_freq_hz(const p4_mpe_alloc_t *a, uint8_t voice_idx);
```
| Parameter | Type & Range | Musical / Mathematical Need |
| :--- | :--- | :--- |
| `num_voices`, `bend_range_semi` | `1..16`, `float` (default `48.0`) | Allocates oldest-releasing/oldest-playing voices and scales per-channel pitch bend via `440 * 2^((note - 69 + pitch_bend * bend_range_semi) / 12)`. |

---

## 5. 4-Track PSRAM Stereo Audio Looper (`p4_looper.h`)

**Header**: [`p4_looper.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_looper.h) • **Source**: [`p4_looper.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_looper.c)

```c
bool p4_looper_init(p4_looper_t *lp, uint32_t sample_rate, uint32_t max_seconds);
void p4_looper_rec_toggle(p4_looper_t *lp, uint8_t track_idx);
void p4_looper_undo(p4_looper_t *lp, uint8_t track_idx);
void p4_looper_set_fx(p4_looper_t *lp, uint8_t track_idx, bool reverse, bool half_speed, float volume);
void p4_looper_process_block(p4_looper_t *lp, const float *in_l, const float *in_r, float *out_l, float *out_r, size_t n);
```
| Parameter | Type & Range | DSP / Memory Need |
| :--- | :--- | :--- |
| `max_seconds` | `uint32_t` (`1..20 s`) | Allocates 4 stereo 16-bit tracks + 4 Undo snapshots in **32 MB PSRAM** (`6 s` @ 48 kHz = `~9.2 MB` total). First recorded track sets `master_length` to beat-sync tracks 2–4. |
| `track_idx` | `uint8_t` (`0..3`) | Selects looper track; `p4_looper_rec_toggle()` snapshots `buf -> undo_buf` before entering overdub (`tanhf(old + in)`). |
| `reverse`, `half_speed`, `volume` | `bool`, `bool`, `0..1` | Sets fractional playhead increment `step = (half_speed ? 0.5 : 1.0) * (reverse ? -1.0 : +1.0)` with clean modulo wrap. |
