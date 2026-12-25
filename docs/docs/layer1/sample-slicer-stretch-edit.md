---
title: Sample Slicing, Time-Stretch & Editing
sidebar_position: 11
---

# Sample Slicing, WSOLA Time-Stretch, Loop FX, Peak Cache & Resampling

Six Layer 1 SDK modules turning the ESP32-P4's 32 MB PSRAM and 7" DSI touchscreen into an MPC / Octatrack / SP-404-class sample workstation.

---

## 1. Sample Editor & Crossfade Loop Builder (`p4_sample_edit.h`)
- **`p4_sample_find_zero_crossing(pcm, num_frames, pos, max_radius)`**: Snaps start/end/slice cursors to the nearest sign-change within `+/- max_radius` frames to eliminate edit clicks.
- **`p4_sample_remove_dc(pcm, num_frames)`**: Subtracts global mean DC offset.
- **`p4_sample_normalize_peak(pcm, num_frames, target_peak)`**: Scales buffer so peak amplitude equals `target_peak` (e.g. `0.95f`).
- **`p4_sample_find_trim_bounds(pcm, num_frames, threshold_lin, &start, &end)`**: Locates active non-silent audio bounds.
- **`p4_sample_reverse(pcm, num_frames)`** & **`p4_sample_fade_in/out(pcm, num_frames, fade_frames, exp_curve)`**: In-place reverse and linear/quadratic fades.
- **`p4_sample_crossfade_loop(pcm, num_frames, loop_start, loop_end, xfade_frames)`**: Equal-power `sin/cos` seam blend across `[loop_end - xfade .. loop_end)` using pre-loop audio so any sustained sample loops seamlessly.
- **`p4_sample_resample(src, src_frames, src_sr, dst, max_dst, dst_sr)`**: 4-point cubic Hermite sample-rate converter.

---

## 2. Auto Transient & Grid Beat Slicer (`p4_slicer.h`)
- **`p4_slicer_slice_grid(s, num_slices, choke_grp)`**: Chops evenly into `1..32` zero-crossing-snapped slices with MPC choke groups.
- **`p4_slicer_slice_transients(s, sensitivity, min_gap_ms, max_slices, choke_grp)`**: Dual-window RMS + high-frequency flux onset detector with zero-crossing snap.
- **`p4_slicer_trigger(s, slice_idx, velocity)`** / **`p4_slicer_render_add(s, out_l, out_r, frames)`**: 8-voice polyphonic slice playback with per-slice pitch, reverse, pan, choke groups, and 2 ms click-free edge fades.

---

## 3. WSOLA Independent Time-Stretch & Pitch-Shift (`p4_timestretch.h`)
- **`p4_timestretch_set(ts, stretch_ratio, pitch_semi)`**: Stretches tempo `0.5x .. 2.0x` via 1024-sample 50%-overlap Hann WSOLA with cross-correlation splice alignment, and transposes pitch `-12 .. +12 st` independently.
- **`p4_timestretch_set_bpm_warp(ts, src_bpm, target_bpm)`**: Automatically locks a loop's tempo to the master clock without changing pitch.

---

## 4. Multi-Resolution Waveform Peak Cache (`p4_wav_peaks.h`)
- **`p4_wav_peaks_build(pk, pcm, num_frames)`**: Precomputes 512 signed `int8_t` min/max peak bins in `< 2 ms`.
- **`p4_wav_peaks_draw(...)`**: Renders zoomable waveforms with highlighted active slice, slice boundary lines, and live playhead cursor at 60 FPS on RGB565 displays.

---

## 5. Performance Loop FX (`p4_loop_fx.h`)
- **`p4_loop_fx_set_stutter(fx, div)`**: BPM-synced Beat-Repeat stutter roll (`1/4`, `1/8`, `1/16`, `1/32`, `1/64`) backed by a PSRAM stereo ring.
- **`p4_loop_fx_set_tape_stop(fx, engage, brake_ms)`**: Exponential vinyl/tape-stop deceleration and spin-up.
- **`p4_loop_fx_set_scrub(fx, active, norm_pos)`** + **`ping_pong`**: Inertia-smoothed touch waveform scrubbing and forward/backward ping-pong playback.

---

## 6. Internal Bus Resampler (`p4_resample.h`)
- **`p4_resample_start(r, threshold)`** + Core 1 IRAM-safe **`p4_resample_push(r, left, right, frames)`**: Captures any live synth/FX bus directly into PSRAM (immediately or threshold-armed) for instant re-slicing.
