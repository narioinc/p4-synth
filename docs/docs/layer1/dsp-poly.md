---
sidebar_position: 4
title: ESP-DSP Poly Synth (p4_dsp.h)
---

# ESP-DSP Polyphonic Synth (`p4_dsp.h`)

`p4_dsp.h` provides a ready-to-use **16-voice polyphonic PolyBLEP virtual analog synthesizer** accelerated with **ESP-DSP PIE 128-bit SIMD** (`dsps_mulc_f32`, `dsps_add_f32`, `dsps_biquad_f32`) plus a **PSRAM-backed Stereo Ping-Pong Delay** and DC blocker.

## Features
- **16 Polyphonic Voices** (`P4_POLY_MAX_VOICES = 16`) with automatic quietest-voice stealing and note-spread stereo panning.
- **Anti-Aliased PolyBLEP Oscillators**: Sawtooth, Square, Triangle, Sine + detuned Sub-Oscillator.
- **PIE SIMD Master Resonant Low-Pass Biquad**: `dsps_biquad_gen_lpf_f32()` + `dsps_biquad_f32()` modulated by a block-rate LFO.
- **PSRAM Stereo Ping-Pong Delay**: 0.75 s (`36,000` samples @ 48 kHz) per channel with soft-clipped (`tanhf`) feedback loop to prevent runaway oscillation.
- **Production DSP Hardening**: Anti-denormal flushing (`< 1e-18f` → `0.0f`), `NaN` protection on biquad state registers and DC blockers, and Nyquist phase-increment clamping (`<= 0.45`).

## Canonical Control IDs

| Macro | ID | Default MIDI CC | Parameter |
| :--- | :--- | :--- | :--- |
| `P4_POLY_CTRL_WAVEFORM` | `100` | CC 70 | 0..1 → Saw / Square / Tri / Sine |
| `P4_POLY_CTRL_SUB_MIX` | `101` | CC 75 | Sub-oscillator mix |
| `P4_POLY_CTRL_DETUNE` | `102` | CC 76 | Sub/unison detune |
| `P4_POLY_CTRL_CUTOFF` | `103` | CC 74 | Master biquad cutoff |
| `P4_POLY_CTRL_RESONANCE` | `104` | CC 71 | Filter Q (`0.707 .. 4.5`) |
| `P4_POLY_CTRL_ATTACK` | `105` | CC 73 | Amp attack (`2 ms .. 1.2 s`) |
| `P4_POLY_CTRL_DECAY` | `106` | CC 77 | Amp decay (`20 ms .. 1.5 s`) |
| `P4_POLY_CTRL_SUSTAIN` | `107` | CC 78 | Amp sustain (`0 .. 1`) |
| `P4_POLY_CTRL_RELEASE` | `108` | CC 72 | Amp release (`20 ms .. 2.0 s`) |
| `P4_POLY_CTRL_LFO_RATE` | `109` | CC 79 | Filter LFO rate (`0.3 .. 14.3 Hz`) |
| `P4_POLY_CTRL_LFO_DEPTH` | `110` | CC 1 | Filter LFO depth |
| `P4_POLY_CTRL_DELAY_TIME` | `111` | CC 91 | Ping-pong delay time (`50 .. 700 ms`) |
| `P4_POLY_CTRL_DELAY_FB` | `112` | CC 92 | Feedback (`0 .. 0.80`) |
| `P4_POLY_CTRL_DELAY_MIX` | `113` | CC 93 | Wet mix (`0 .. 0.75`) |
| `P4_POLY_CTRL_VOLUME` | `114` | CC 7 | Master ES8311 DAC volume |

## Function Reference

### `p4_poly_synth_default()`
```c
p4_poly_synth_t *p4_poly_synth_default(void);
```
Returns the static 16-byte-aligned internal DRAM instance of `p4_poly_synth_t`.

### `p4_poly_synth_init()`
```c
void p4_poly_synth_init(p4_poly_synth_t *synth, uint32_t sample_rate);
```
Zeroes voice states, allocates the stereo ping-pong delay lines in 32 MB PSRAM, initializes default patch values, and computes initial biquad filter coefficients.

### `p4_poly_synth_register_controls()`
```c
void p4_poly_synth_register_controls(void);
```
Registers all 15 canonical `P4_POLY_CTRL_*` parameters into `p4_controls` with their default MIDI CC bindings and Web UI groups (`Osc`, `Filter`, `Env`, `Mod`, `FX`, `Master`).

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
Drop-in `p4_audio_render_cb_t` implementation. Pass `p4_poly_synth_default()` as `user_ctx` in `p4_audio_config_t`.
