---
title: Automation, Patch Morph, Generative & MPE
sidebar_position: 9
---

# Automation, Patch Morph, Generative & MPE

Four performance, sequencing, and expressive-control modules for building Elektron-style grooveboxes, generative modular sequencers, X/Y morphing synths, and MPE instruments.

---

## 1. Parameter Locks & Motion Sequencer (`p4_automation.h`)

Manages up to `16` independent automation lanes across up to `64` steps with a `64`-bit lock mask (`uint64_t`) and single-level undo per lane.

### `int p4_auto_add_lane(p4_automation_t *a, uint16_t param_id, uint8_t length, float base_value, bool smooth)`
- **`param_id`**: Target `p4_controls` or synth parameter ID.
- **`length` (`[1..64]`)**: Independent per-lane step count (enables polymetric modulation!).
- **`base_value` (`[0..1]`)**: Fallback value used on every unlocked step.
- **`smooth`**: `false` = stepped Elektron-style p-locks; `true` = continuous linear interpolation between adjacent locked steps (motion sequencing).

### `float p4_auto_eval(const p4_automation_t *a, int lane_idx, uint8_t step, float step_frac)`
- **`step`**: Current sequencer step index (wrapped modulo `lane.length`).
- **`step_frac` (`[0.0..1.0)`)**: Sub-step phase fraction for smooth sample-accurate motion interpolation between the previous and next locked steps.

### `void p4_auto_record_live(p4_automation_t *a, uint16_t param_id, uint8_t current_step, float value)`
When `a->record_armed == true`, live knob/fader/MIDI movements lock into `current_step`; when disarmed, they update `base_value` without overwriting existing locks.

---

## 2. Macro Scene & X/Y Patch Morphing (`p4_preset_morph.h`)

Interpolates up to `64` synth parameters across 2 scenes (1D fader) or 4 corner scenes (2D bilinear X/Y touch pad).

### `void p4_morph_set_param_rule(p4_preset_morph_t *m, uint8_t param_idx, p4_morph_curve_t curve, bool locked)`
- **`curve`**: `P4_MORPH_CURVE_LINEAR`, `P4_MORPH_CURVE_SMOOTHSTEP` (`3*t^2 - 2*t^3`), `P4_MORPH_CURVE_EXP` (`t^2`), or `P4_MORPH_CURVE_STEP` (discrete snap at `0.5` for waveform/mode switches).
- **`locked`**: When `true`, parameter holds its Scene A value regardless of morph position (ideal for master volume or tuning).

### `void p4_morph_eval_xy(const p4_preset_morph_t *m, float x, float y, float *out_params)`
Evaluates bilinear interpolation across corners `A(0,0), B(1,0), C(0,1), D(1,1)` after applying each parameter's individual morph curve.

---

## 3. Generative & Euclidean Pattern Engine (`p4_generative.h`)

### `uint64_t p4_gen_euclidean(uint8_t pulses, uint8_t steps, uint8_t rotation)`
- **`pulses` (`k`)**: Number of active triggers distributed as evenly as possible across `steps` (`n`) using the exact Bjorklund/Bresenham accumulator.
- **`steps` (`n in [1..64]`)**: Total pattern length.
- **`rotation`**: Circular phase offset in steps.
- Returns a `64`-bit trigger mask (bit `i` = step `i`).

### `void p4_turing_init(p4_turing_t *tm, uint32_t seed, uint8_t length, uint8_t root_note, uint16_t scale_mask)`
- **`length` (`[2..16]`)**: Shift-register loop length in steps.
- **`lock_prob` (`[0.0..1.0]`)**: Probability of inverting the recycled MSB (`0.0` = locked repeating loop, `0.5` = pure random walk, `1.0` = double-length inverted loop).
- **`scale_mask`**: 12-bit pitch-class mask (e.g., `0x05AD` natural minor, `0x0AB5` major); `p4_turing_step()` quantizes the top 8 register bits directly into the active scale across `octave_span` octaves.

---

## 4. MPE (MIDI Polyphonic Expression) Router (`p4_mpe.h`)

### `void p4_mpe_configure_zone(p4_mpe_t *mpe, bool upper_zone, uint8_t member_count, float member_pb_semi, float master_pb_semi)`
- **`upper_zone`**: `false` = Lower Zone (Ch 1 master, Ch 2..N members); `true` = Upper Zone (Ch 16 master, Ch 15.. members).
- **`member_pb_semi`**: Per-note pitch-bend range (standard MPE default: `±48.0` semitones).
- **`master_pb_semi`**: Global master-channel pitch-bend range (default `±2.0` semitones).

### `void p4_mpe_process_midi(p4_mpe_t *mpe, uint8_t status, uint8_t d1, uint8_t d2)`
Routes Note On/Off (including release velocity), per-note Pitch Bend (`0xE0`), Timbre/Slide (`CC 74`), and Channel Pressure (`0xD0`) to the voice owning that member channel and fires `p4_mpe_cb_t`. `p4_mpe_voice_freq_hz()` computes exact Hz combining base note + per-note PB + master PB.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_auto_add_lane()` / `eval()` / `record_live()` | Core 1 (`~8.5 KB` SRAM for 16 lanes × 64 steps × 2 undo) | Never allocate `p4_automation_t` on a task stack (`> 8 KB` overflows Core 1 stack!). `p4_auto_eval()` scans locked steps on smooth lanes. | Allocate `static p4_automation_t`; evaluate active lanes **once per 64-frame block** (`750 Hz`) rather than per sample. |
| `p4_morph_set_param_rule()` / `eval_xy()` | Core 1 or Core 0 (`~1.5 KB` SRAM) | Evaluating all `64` parameters with `SMOOTHSTEP`/`EXP` curves on every sample wastes CPU. | Call `p4_morph_eval_xy()` only when `(x, y)` changes (or once per 64-frame block) and set `locked = true` for static parameters. |
| `p4_gen_euclidean()` & `p4_turing_init/step()` | Core 0 or Core 1 (`< 64 B` SRAM) | O(steps) integer loop — negligible cost (`< 1 µs`), safe on either core. | Cache the returned `uint64_t` bitmask and recompute `p4_gen_euclidean()` only when `pulses`/`steps`/`rotation` changes. |
| `p4_mpe_configure_zone()` / `process_midi()` / `voice_freq_hz()` | Core 0/1 (`< 1 KB` SRAM) | `p4_mpe_voice_freq_hz()` invokes `powf(2.0f, ...)`! Calling per sample across 16 MPE voices burns `~5%` Core 1. | Call `p4_mpe_voice_freq_hz()` **once per 64-frame block** (or inside the pitch-bend/note-on callback) and cache the voice phase increment `dphi`. |
