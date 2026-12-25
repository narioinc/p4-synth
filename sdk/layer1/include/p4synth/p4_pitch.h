#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_pitch.h
 * @brief Stereo Dual-Grain Hann-Windowed Pitch Shifter & Shimmer Feedback Engine.
 *
 * Real-time ±12 semitone pitch shifting with 180-degree phase-offset dual grains
 * and optional pitch-shifted feedback for ambient shimmer tails.
 */

#define P4_PITCH_BUF_LEN 4096 /* Power of 2 (~85 ms grain window @ 48 kHz) */

typedef struct {
    float    sr;
    float    semitones;      /*!< Pitch shift in semitones (-12 .. +12) */
    float    mix;            /*!< Dry/wet mix (0..1) */
    float    shimmer_fb;     /*!< Shimmer feedback amount (0..0.78) */
    float    phase;          /*!< Dual-grain crossfade phase [0..1) */
    uint32_t wr;
    float    lp_l, lp_r;
    float    buf_l[P4_PITCH_BUF_LEN];
    float    buf_r[P4_PITCH_BUF_LEN];
} p4_pitch_shifter_t;

/**
 * @brief Initialize a stereo dual-grain Hann-windowed Pitch Shifter / Shimmer engine.
 */
void p4_pitch_init(p4_pitch_shifter_t *p, float sample_rate);

/**
 * @brief Configure pitch shift (-12..+12 semitones), dry/wet mix (0..1), and shimmer feedback (0..0.78).
 */
void p4_pitch_set(p4_pitch_shifter_t *p, float semitones, float mix, float shimmer_fb);

/**
 * @brief Process stereo audio block in-place (Core 1 safe, zero heap alloc).
 */
void p4_pitch_process_block(p4_pitch_shifter_t *p, float *left, float *right, size_t n);

#ifdef __cplusplus
}
#endif
