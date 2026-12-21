---
sidebar_position: 5
title: Advanced Synthesis, Spectral & Looper
---

# Advanced Synthesis, Spectral & Looper Modules

Five optional, zero-conflict Layer 1 DSP headers leveraging the **400 MHz ESP32-P4 + 128-bit PIE SIMD + 32 MB PSRAM**.

---

## 1. Morphing Wavetable Oscillator (`p4_wavetable.h`)

**Header**: [`p4_wavetable.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wavetable.h) • **Source**: `sdk/layer1/dsp/p4_wavetable.c`

Stores multi-frame `2048`-sample wavetables (Serum / Vital format) in **32 MB PSRAM** and performs bilinear interpolation across phase (`& 2047`) and frame morph position (`0..1`), with real-time `BEND`, `SYNC`, and `FOLD` phase/wave warping.

| Function | Parameters & DSP Need |
| :--- | :--- |
| `p4_wt_bank_init_builtin(bank)` | Synthesizes a 16-frame harmonic morph bank in PSRAM (Sine → Saw → PWM → Formant → Bell). |
| `p4_wt_bank_load_sd(bank, dir)` | Loads a 16-bit PCM multi-frame `.wav` wavetable from microSD into PSRAM (`num_frames = total_frames / 2048`). |
| `p4_wt_osc_process(osc, freq_hz)` | Advances phase `dphi = clamp(freq_hz / sr, 0, 0.45)`, applies `warp_mode`, bilinearly morphs `f0..f1`, and returns `[-1, +1]`. |

---

## 2. Physical Modeling (`p4_physmod.h`)

**Header**: [`p4_physmod.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_physmod.h) • **Source**: `sdk/layer1/dsp/p4_physmod.c`

### Karplus-Strong Plucked String (`p4_karplus_t`)
- `p4_ks_pluck(ks, freq_hz, velocity, brightness, damping)`: Sizes the waveguide delay line `L = Fs / freq_hz`, seeds it with a lowpass-filtered noise burst (pick excitation), and sets loop damping (`0.960..0.9992`).
- `p4_ks_process(ks)`: Computes 1-sample waveguide feedback with weighted 2-point string absorption lowpass.

### 16-Mode Parallel Modal Resonator (`p4_modal_bank_t`)
- `p4_modal_tune(m, base_freq_hz, structure, brightness, damping)`: Tunes 16 parallel 2-pole damped cosine resonators (`y[n] = a1*y[n-1] + a2*y[n-2] + gain*exc`). `structure` (`0..1`) morphs partial ratios from harmonic strings (`1, 2, 3, 4...`) to metallic bell modes (`1, 2, 2.76, 4.07, 5.40...`).
- `p4_modal_process(m, exciter)`: Excites all 16 modes with an impulse, mallet noise, or live line-in signal.

---

## 3. 16-Band Channel Vocoder & PIE FFT Spectrum (`p4_spectral.h`)

**Header**: [`p4_spectral.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_spectral.h) • **Source**: `sdk/layer1/dsp/p4_spectral.c`

### 16-Band Channel Vocoder (`p4_vocoder_t`)
- `p4_vocoder_set(v, attack_ms, release_ms, q, gain)`: Tunes 16 logarithmically spaced Cytomic SVF bandpass pairs from `120 Hz` to `7.2 kHz`.
- `p4_vocoder_process_block(v, modulator, carrier, out, n)`: Tracks per-band vocal envelope on `modulator` (e.g. `p4_audio_in_left()` from ES8311 mic/line-in) and imprints it onto `carrier` (synth chords).

### 64-Band ESP-DSP PIE FFT Spectrum Analyzer (`p4_spectrum_t`)
- `p4_spectrum_push_block(s, mono_in, n)`: Lock-free Core 1 capture into a 256-sample ring buffer.
- `p4_spectrum_compute(s)`: Runs Hann-windowed ESP-DSP `dsps_fft2r_fc32` + `dsps_bit_rev_fc32` on Core 0 and converts magnitudes to 64 dB-scaled smoothed bars (`-60 dB .. -5 dB`).
- `p4_spectrum_draw(s, x, y, w, h, bar_color, bg_color)`: Draws the live spectrum directly onto `p4_display`.

---

## 4. 16-Slot Modulation Matrix & MPE Allocator (`p4_modmatrix.h`)

**Header**: [`p4_modmatrix.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_modmatrix.h) • **Source**: `sdk/layer1/dsp/p4_modmatrix.c`

- **Mod Matrix (`p4_mod_matrix_t`)**: Routes up to 16 bipolar (`-1..+1`) slots from `LFO1/2`, `ENV1`, `VELOCITY`, `KEYTRACK`, `MODWHEEL`, `AFTERTOUCH`, `TOUCH_X/Y`, and `RANDOM_SH` to any synth parameter destination via `p4_mod_set_slot()`, `p4_mod_set_source()`, `p4_mod_process()`, and `p4_mod_get_dest(m, dst_id, base_val)`.
- **MPE Voice Allocator (`p4_mpe_alloc_t`)**: Tracks per-note member channel, `±48` semitone per-note pitch bend, CC74 slide, and channel/poly pressure via `p4_mpe_handle_event()` and `p4_mpe_voice_freq_hz()`.

---

## 5. 4-Track PSRAM Stereo Audio Looper (`p4_looper.h`)

**Header**: [`p4_looper.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_looper.h) • **Source**: `sdk/layer1/dsp/p4_looper.c`

Allocates 4 stereo 16-bit tracks + per-track Undo snapshots in **32 MB PSRAM** (`master_length` beat-syncs tracks 2–4 to track 1):
- `p4_looper_init(lp, sample_rate, max_seconds)`
- `p4_looper_rec_toggle(lp, track_idx)` (`EMPTY → RECORDING → PLAYING → OVERDUBBING`)
- `p4_looper_undo(lp, track_idx)` / `p4_looper_mute_toggle()` / `p4_looper_clear()`
- `p4_looper_set_fx(lp, track_idx, reverse, half_speed, volume)`
- `p4_looper_process_block(lp, in_l, in_r, out_l, out_r, n)`
