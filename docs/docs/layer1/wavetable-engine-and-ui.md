---
sidebar_position: 12
title: Advanced Wavetable Engine & UI Kit
---

# Advanced Wavetable Synthesis & UI Widget Kit (`p4_wavetable.h` & `p4_wt_ui.h`)

P4-Synth's Layer 1 wavetable engine combines **parametric wave sections**, **hand-drawn freehand waveforms**, **6-stage mathematical & musical guardrails**, **Real-FFT 8-octave anti-Gibbs mipmaps**, **10 phase/amplitude warp modes**, **7× stereo unison**, and **5 ready-to-use RGB565 touchscreen UI widgets**.

> For full internal design equations and ESP32-P4 cache/cycle architecture, see [`docs/WAVETABLE_ENGINE_DESIGN.md`](https://github.com/narioinc/p4-synth/blob/main/docs/WAVETABLE_ENGINE_DESIGN.md).

---

## 1. Parametric Wave Sections & Hand-Draw Guardrails (`p4_wavetable.h`)

### Parametric Wave Sections (`p4_wt_section_t`)
Construct any `2048`-sample single-cycle waveform from `1..16` contiguous sections:

| Section Type | Curve Law | Musical Role |
| :--- | :--- | :--- |
| `P4_WT_SEC_TENSION` | Rational tension `g(t) = (1-k)t / (1-k*t)` | Concave / linear / convex analog ramps & sharkfins |
| `P4_WT_SEC_SMOOTHSTEP` | Cubic `3t²-2t³` or Quintic `6t⁵-15t⁴+10t³` | $C^1/C^2$ zero-slope joints (guaranteed click-free) |
| `P4_WT_SEC_COSINE` | Skewed half-cosine `0.5*(1 - cos(pi * t^gamma))` | Warm organ/bell transitions |
| `P4_WT_SEC_SINE_LOBE` | Linear bridge + `1..8` windowed resonant sine lobes | Instant vocal formants & resonant sync packets |
| `P4_WT_SEC_PULSE_STEP` | Variable-duty raised-cosine slewed plateau | Punchy pulse/staircase without Gibbs horns |
| `P4_WT_SEC_TRI_PEAK` | Skewed triangle peak (`t_peak = 0.5 + 0.45*tension`) | Variable-symmetry triangle / sawtooth |
| `P4_WT_SEC_MONOTONE_CUBIC` | Fritsch-Carlson Monotone Cubic Hermite spline | Smooth curve guaranteed never to overshoot `[-1, +1]` |

### 6-Stage Mathematical & Musical Guardrails (`p4_wt_apply_guardrails`)
Every freehand stroke or section curve runs through six automatic guardrails on Core 0 (`< 0.15 ms`):
1. **Stroke Resampling, Grid Snap & Symmetry**: Smoothstep stroke bridging across fast touch swipes, optional `X/Y` grid quantization (`1/8..1/32`), and `MIRROR` / `INVERT` wave symmetry.
2. **Cyclic Seam Closure (`P4_WT_SEAM_ZERO_LOCK` / `P4_WT_SEAM_CYCLIC_BRIDGE`)**: Eliminates periodic `frame[2047] -> frame[0]` wrap-around clicks ($C^0$ value + $C^1$ slope continuity).
3. **Steep-Cliff Slew Limiter (Anti-Gibbs)**: Eases 1-sample vertical jumps via a local raised-cosine S-curve and applies a **12% raised-cosine spectral shoulder** before each mipmap's Nyquist cutoff.
4. **Zero-Phase 7-Tap Circular Savitzky-Golay Filter**: Strips capacitive touch-jitter fizz (`H50+`) with zero phase lag while preserving peak height.
5. **Exact DC Offset Removal**: Subtracts mean DC and zeroes FFT bin `0`.
6. **Fundamental Phase Lock & Constant-Loudness RMS Normalization**: Rotates harmonic phases so `H1` starts at phase `0` (preventing mid-morph phase-cancellation dips) and normalizes RMS to `0.48` (`-6.4 dBFS`) under a `0.95` peak ceiling.

| Guardrail Preset | Seam Mode | Smoothing | Best For |
| :--- | :--- | :--- | :--- |
| `P4_WT_GUARD_SILKY` | Zero-Lock (`64` smp) | 2× SG + Anti-Gibbs + Phase Lock + RMS | Freehand finger drawing (impossible to draw a clicky wave) |
| `P4_WT_GUARD_CRISP` | Cyclic Bridge (`24` smp) | 6-smp slew + Anti-Gibbs + RMS | Analog & parametric wave sections |
| `P4_WT_GUARD_RAW_CHIP` | Cyclic Bridge (`8` smp) | `1/16` X + `1/8` Y snap + Peak Norm | Stepped chiptune/8-bit tables with alias-free upper octaves |

---

## 2. Real-FFT 8-Octave Mipmaps, Spectral Morph & Live Editing

```c
bool p4_wt_editable_init(p4_wt_editable_t *ed, uint16_t num_frames);
bool p4_wt_editable_commit_frame(p4_wt_editable_t *ed, uint16_t frame_idx);
bool p4_wt_editable_commit_sections(p4_wt_editable_t *ed, uint16_t frame_idx);
bool p4_wt_editable_commit_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx);
bool p4_wt_editable_morph_fill(p4_wt_editable_t *ed, uint16_t f_start, uint16_t f_end, bool spectral);
bool p4_wt_bank_bake_mipmaps(p4_wavetable_bank_t *bank, bool anti_gibbs, bool phase_align);
bool p4_wt_bank_save_sd_wav(const p4_wavetable_bank_t *bank, const char *wav_path);
```

- **Packed `N/2` Real-FFT Baker**: Uses `1024`-complex ESP-DSP PIE `dsps_fft2r_fc32` to compute exact `2048`-sample FFT/IFFTs, baking all 8 octave mipmaps (`512 -> 256 -> 128 -> 64 -> 32 -> 16 -> 8 -> 2` harmonics) in **`< 0.9 ms`** on Core 0.
- **Spectral Keyframe Morph Fill (`spectral = true`)**: Interpolates harmonic magnitudes linearly and phases along the shortest circular arc across intermediate frames.
- **Zero-Click A/B Live Swap**: `p4_wt_editable_t` maintains two 64-byte-aligned PSRAM pyramids (`mip_slots[0..1]`); Core 0 bakes into the inactive slot and bumps `edit_gen`, while Core 1 crossfades `old_slot -> new_slot` across one 64-sample (`1.33 ms`) DMA block with zero locks.
- **Serum/Vital `.WAV` Compatibility**: `p4_wt_bank_load_sd()` automatically bakes 8-octave mipmaps for imported `.wav` tables; `p4_wt_bank_save_sd_wav()` exports 16-bit PCM with a standard `clm ` (`<!>2048`) chunk.

---

## 3. 10 Warp Modes, 7× Stereo Unison & Sub Oscillator (`Core 1`)

```c
void p4_wt_voice_init(p4_wt_voice_t *v, const p4_wavetable_bank_t *bank, float sample_rate);
void p4_wt_voice_set_unison(p4_wt_voice_t *v, uint8_t voices, float detune_cents,
                            p4_wt_detune_curve_t curve, float spread, float center_blend);
void p4_wt_voice_note_on(p4_wt_voice_t *v, float freq_hz, uint32_t rng_seed);
void p4_wt_voice_process_block(p4_wt_voice_t *v, float freq_hz, const float *fm_in,
                               float *out_l, float *out_r, size_t nframes, bool accumulate);
```

- **10 Warp Modes**: `NONE`, `BEND` (Asym +/-), `SYNC` (PolyBLEP Hard Sync), `FOLD` (2× Oversampled Wavefolder), `BEND_PINCH` (Symmetric Bend +/-), `MIRROR`, `SYNC_WIN` (Half-sine Windowed Sync — 100% click-free), `PWM`, `FLIP`, `FM_PM` (Through-Zero Audio-Rate Phase Mod from `fm_in`), and `QUANTIZE`.
- **Cache-Coherent 7× Unison**: Block-hoisted mipmap and frame pointers keep both active `2064`-float guard-sampled frames (`16.5 KB`) hot in ESP32-P4's `32 KB` L1 D-Cache across all `1..7` unison lanes, using `Q0.32` branchless phase accumulators and zero-`libm` `p4_fastmath.h` primitives in `IRAM_ATTR`.

---

## 4. Ready-to-Use UI Widget Kit (`p4_wt_ui.h`)

**Header**: [`p4_wt_ui.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wt_ui.h) • **Source**: [`p4_wt_ui.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/display/p4_wt_ui.c)

| Widget | Draw & Touch APIs | Features |
| :--- | :--- | :--- |
| **3D Isometric Cascade** | `p4_ui_wt_3d_init / draw / touch` | 1D horizon occlusion buffer, active morph slice highlight, post-warp overlay, X/Y `Warp × Morph` drag |
| **Wave & Section Editor** | `p4_ui_wt_editor_init / draw / touch / cycle_sec_type / split_section` | Freehand pencil + draggable section nodes & tension handles, raw ghost vs guardrail-eased curve, green seam markers |
| **FFT Harmonic Painter** | `p4_ui_wt_harmonics_init / draw / touch` | Touch-paintable `H1..H64` magnitude bars + bipolar phase strip synced live via IFFT |
| **Live Warp Scope** | `p4_ui_wt_draw_warp_scope` | Pre-warp ghost wave behind live post-warp cycle preview |
| **Keyframe Filmstrip** | `p4_ui_wt_draw_filmstrip / touch_filmstrip` | 16 miniature live waveform thumbnails with active keyframe & morph playhead badges |

---

## 5. Hardware & Real-Time Optimization Caveats

| Operation | Core / Memory | Caveat & Best Practice |
| :--- | :--- | :--- |
| `p4_wt_editable_init()` (`16` frames) | Core 0 (**`2.0 MB` PSRAM**) | Allocates two 64-byte-aligned A/B pyramids (`8 mips × 16 × 2064 × 4 B × 2`). Safe for dual-oscillator synths (`4.0 MB` total out of `32 MB` PSRAM). |
| `p4_wt_editable_commit_*()` / `morph_fill()` | **Core 0 only** | Runs 2048-pt Real-FFT (`~0.85 ms` per frame). Never call from Core 1 `render_cb`. |
| `p4_wt_voice_process_block()` | Core 1 `IRAM_ATTR` | Share one `p4_wavetable_bank_t` across all polyphonic voices; with `6` voices × `5` unison (`30` oscs), Core 1 usage stays ~`18–24%` @ 48 kHz. |
