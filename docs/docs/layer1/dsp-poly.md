---
sidebar_position: 4
title: ESP-DSP & Poly Synth (p4_dsp.h)
---

# ESP-DSP Polyphonic Synthesizer (`p4_dsp.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_dsp.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_dsp.h)  
**Source**: [`sdk/layer1/dsp/p4_dsp_poly.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/dsp/p4_dsp_poly.c)

`p4_dsp.h` provides a ready-to-use **16-voice polyphonic virtual-analog synthesizer** backed by **ESP-DSP** PIE 128-bit SIMD math, band-limited **PolyBLEP** oscillators, a stability-clamped **Chamberlin State-Variable Filter (SVF)**, exponential ADSR envelopes, LFO modulation, and a stereo ping-pong delay line.

---

## Core DSP Mathematics Inside `p4_dsp_poly.c`

1. **MIDI Note to Frequency**:
   ```text
   f(n) = 440.0 * 2^((n - 69 + bend_semitones) / 12.0)
   dphi = f(n) / Fs    (clamped <= 0.45 to stay below Nyquist and avoid PolyBLEP div-by-zero)
   ```
2. **PolyBLEP Anti-Aliasing Residual**:
   At waveform discontinuities (`phi < dphi` or `phi > 1 - dphi`), a 2nd-order polynomial step correction is subtracted from naive Sawtooth and Square waves:
   ```text
   if (phi < dphi):       t = phi / dphi;         residual =  t + t - t*t - 1.0
   if (phi > 1.0 - dphi): t = (phi - 1.0) / dphi; residual =  t*t + t + t + 1.0
   ```
   This suppresses harsh aliasing harmonics by ~25 dB at minimal CPU cost.
3. **Chamberlin SVF Stability Clamping**:
   ```text
   f_svf = 2.0 * sin(PI * fc / Fs),   q = 1.0 / Q
   ```
   Chamberlin's 2-integrator SVF diverges when `f_svf >= 1.0`. `p4_dsp_poly.c` clamps `f_svf <= 0.85` and `q >= 0.12`, flushes subnormal states (`|x| < 1e-20f -> 0`), and resets `lp`/`bp` integrators on voice re-trigger so the filter can never blow up to `NaN`.
4. **Stereo Ping-Pong Delay Limiting**:
   Feedback loops pass through `tanhf()` soft saturation so high feedback values (`> 0.85`) self-oscillate musically instead of clipping or overflowing.

---

## Canonical Control IDs (`P4_POLY_CTRL_*`)

| ID | Constant | Normalized `0..1` Mapping | Default MIDI CC |
| :--- | :--- | :--- | :--- |
| `100` | `P4_POLY_CTRL_WAVEFORM` | `0.00–0.24` Saw, `0.25–0.49` Square, `0.50–0.74` Tri, `0.75–1.0` Sine | — |
| `101` | `P4_POLY_CTRL_SUB_MIX` | `-1` octave sub-oscillator gain (`0..1`) | — |
| `102` | `P4_POLY_CTRL_DETUNE` | Sub/unison pitch spread (`0..±15` cents) | — |
| `103` | `P4_POLY_CTRL_CUTOFF` | Exponential cutoff (`80 Hz .. 12 kHz`) | `CC 74` |
| `104` | `P4_POLY_CTRL_RESONANCE` | Filter Q (`0.7 .. 8.0`) | `CC 71` |
| `105–108` | `ATTACK` / `DECAY` / `SUSTAIN` / `RELEASE` | Exponential ADSR envelope times & sustain level | — |
| `109–110` | `LFO_RATE` / `LFO_DEPTH` | Sine LFO frequency (`0.1..15 Hz`) & filter/pitch depth | `CC 1` |
| `111–113` | `DELAY_TIME` / `DELAY_FB` / `DELAY_MIX` | Stereo ping-pong delay (`40..800 ms`), feedback, wet mix | — |
| `114` | `P4_POLY_CTRL_VOLUME` | Master output gain (`0..1`) | `CC 7` |

---

## Function-Level API Reference

### `p4_poly_synth_init()`
```c
void p4_poly_synth_init(p4_poly_synth_t *synth, uint32_t sample_rate);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `synth` | `p4_poly_synth_t *` (non-NULL) | Pointer to the synth state instance to zero-initialize, reset all 16 voice envelopes/SVF integrators, and set musical default parameters. |
| `sample_rate` | `uint32_t` (`44100` or `48000`) | Sets `inv_sr = 1.0f / sample_rate` used for every oscillator phase increment, SVF cutoff coefficient, ADSR time constant, and delay line sample tap length. |

---

### `p4_poly_synth_default()`
```c
p4_poly_synth_t *p4_poly_synth_default(void);
```
Returns a pointer to the SDK's pre-allocated static `p4_poly_synth_t` singleton (placed in internal SRAM for fast Core 1 cache hits). No parameters.

---

### `p4_poly_synth_register_controls()`
```c
void p4_poly_synth_register_controls(void);
```
Registers all 15 `P4_POLY_CTRL_*` parameters with `p4_controls` (`p4_ctrl_register()`) so they immediately appear as rotary knobs and faders in `http://p4-synth.local` and respond to standard MIDI CCs (`CC 1`, `CC 7`, `CC 71`, `CC 74`). No parameters.

---

### `p4_poly_synth_render()`
```c
void p4_poly_synth_render(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx
);
```
Matches `p4_audio_render_cb_t` directly so it can be passed straight into `p4_audio_config_t.render_cb`.

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `left` / `right` | `float *` (16-byte aligned) | Output stereo buffers accumulating all active polyphonic voices and stereo ping-pong delay wet signal. |
| `num_frames` | `size_t` (`32..128`) | Number of stereo frames to render for the current DMA block. |
| `events` / `num_events` | `const p4_event_t *`, `size_t` | Block event batch processed before sample synthesis (triggers voice allocation/stealing on `NOTE_ON`, release on `NOTE_OFF`, pitch bend, and parameter updates on `P4_EVT_CTRL_VALUE`). |
| `user_ctx` | `void *` | Pointer to `p4_poly_synth_t *` (falls back to `p4_poly_synth_default()` if `NULL`). |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_poly_synth_init()` | Core 0 startup (or audio stopped) | Zeroes all 16 voices and the stereo delay buffer. Calling while `p4_poly_synth_render()` is running on Core 1 causes race conditions and loud pops. | Call once before `p4_audio_start()`. Allocate custom `p4_poly_synth_t` structs in `static` DRAM or PSRAM — never as a local variable on a task stack. |
| `p4_poly_synth_default()` | Core 0 / Core 1 | Shares one static SRAM singleton across the whole app. | Use only when running a single VA synth instance; for multi-track synths (e.g. `P4-NOVA`), allocate dedicated per-track state structs so tracks don't overwrite each other. |
| `p4_poly_synth_register_controls()` | Core 0 startup only | Registers `15` control slots (`IDs 100..114`) in `p4_controls` (max 64 total). | Avoid colliding custom synth control IDs with `100..114` if you use the built-in poly synth alongside custom engines. |
| `p4_poly_synth_render()` | Core 1 `render_cb` | CPU scales linearly with active voices (`16` voices × PolyBLEP + SVF + ADSR ≈ `18–25%` Core 1 @ 48 kHz). Long `RELEASE` times keep silent voices alive and burning CPU. | Gate/deactivate voices as soon as `env < 1e-4f`; if stacking multiple poly synths + heavy FX (convolution/granular), cap active voice count to `6–8` per track to stay safely under `70%` Core 1 load. |
