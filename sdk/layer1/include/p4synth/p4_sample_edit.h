#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sample_edit.h
 * @brief PSRAM Sample Editing, Normalization, Zero-Crossing Snap & Crossfade Loop Builder.
 *
 * Non-realtime / Core 0 editing utilities operating on mono float32 sample buffers
 * in PSRAM: zero-crossing snapping, auto-trim silence, peak/RMS normalization,
 * DC-offset removal, reverse, linear/exponential fades, equal-power crossfade
 * loop stitching, and sample-rate conversion.
 */

/**
 * @brief Search within +/- max_radius frames of pos for the nearest rising/falling zero-crossing.
 * @param pcm         Mono float32 audio buffer.
 * @param num_frames  Total buffer length in frames.
 * @param pos         Target sample index.
 * @param max_radius  Maximum search window in frames on either side of pos.
 * @return Snapped sample index (or pos unchanged if no crossing found).
 */
uint32_t p4_sample_find_zero_crossing(const float *pcm, uint32_t num_frames,
                                      uint32_t pos, uint32_t max_radius);

/**
 * @brief Remove DC bias by subtracting the mean sample value across [0 .. num_frames).
 */
void p4_sample_remove_dc(float *pcm, uint32_t num_frames);

/**
 * @brief Scale sample buffer so its maximum absolute peak equals target_peak (e.g. 0.95f).
 * @return Applied linear gain multiplier (1.0f if buffer is silent).
 */
float p4_sample_normalize_peak(float *pcm, uint32_t num_frames, float target_peak);

/**
 * @brief Detect leading and trailing silence below threshold_lin and return active [out_start, out_end).
 */
void p4_sample_find_trim_bounds(const float *pcm, uint32_t num_frames, float threshold_lin,
                                uint32_t *out_start, uint32_t *out_end);

/**
 * @brief Reverse a mono float32 sample buffer in-place.
 */
void p4_sample_reverse(float *pcm, uint32_t num_frames);

/**
 * @brief Apply a click-free fade-in over the first fade_frames samples (exp_curve=true for smooth S/exp).
 */
void p4_sample_fade_in(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve);

/**
 * @brief Apply a click-free fade-out over the last fade_frames samples.
 */
void p4_sample_fade_out(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve);

/**
 * @brief Stitch a click-free equal-power crossfade across a sustain loop seam [loop_start .. loop_end).
 *
 * Blends the pre-loop region [loop_start - xfade_frames .. loop_start) into the
 * tail [loop_end - xfade_frames .. loop_end) using equal-power sin/cos weights so
 * looping back to loop_start is completely seamless.
 */
void p4_sample_crossfade_loop(float *pcm, uint32_t num_frames,
                              uint32_t loop_start, uint32_t loop_end,
                              uint32_t xfade_frames);

/**
 * @brief Resample mono float32 PCM from src_sr to dst_sr using 4-point cubic Hermite interpolation.
 * @return Number of output frames written into dst (clamped to max_dst_frames).
 */
uint32_t p4_sample_resample(const float *src, uint32_t src_frames, uint32_t src_sr,
                            float *dst, uint32_t max_dst_frames, uint32_t dst_sr);

#ifdef __cplusplus
}
#endif
