#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_timestretch.h
 * @brief Real-Time Independent Time-Stretch & Pitch-Shift (WSOLA + Automatic BPM Warp).
 *
 * Implements Waveform Similarity Overlap-Add (WSOLA) with cross-correlation
 * splice alignment so drum breaks and melodic loops stretch cleanly from 0.5x to
 * 2.0x speed without altering pitch, or transpose +/-12 semitones independently.
 */

#define P4_WSOLA_WIN_LEN     1024  /* ~21.3 ms Hann analysis/synthesis window @ 48 kHz */
#define P4_WSOLA_HOP_SYN     512   /* 50% overlap synthesis hop (constant-sum Hann!) */
#define P4_WSOLA_SEARCH_RAD  192   /* +/- 4 ms cross-correlation search window */

typedef struct {
    const float *pcm;              /*!< Source mono float32 loop buffer in PSRAM */
    uint32_t     num_frames;
    float        sample_rate;
    float        stretch_ratio;    /*!< Playback time speed [0.5 = half-speed .. 2.0 = double-speed] */
    float        pitch_semi;       /*!< Independent pitch transposition [-12.0 .. +12.0] */
    bool         loop;             /*!< Wrap seamlessly at end of sample */
    bool         playing;
    double       ana_pos;          /*!< Current analysis cursor in source PCM */
    uint32_t     last_best_pos;    /*!< Last splice-aligned source frame (for WSOLA continuity) */
    float        ola_buf[P4_WSOLA_WIN_LEN];
    uint32_t     ola_read;
    float        pitch_phase;
    float        prev_samp;
    float        curr_samp;
} p4_timestretch_t;

/**
 * @brief Initialize WSOLA time-stretcher bound to a mono float32 sample buffer.
 */
void p4_timestretch_init(p4_timestretch_t *ts, const float *pcm, uint32_t num_frames, float sample_rate);

/**
 * @brief Set independent tempo speed ratio [0.5 .. 2.0] and pitch transposition [-12 .. +12 st].
 */
void p4_timestretch_set(p4_timestretch_t *ts, float stretch_ratio, float pitch_semi);

/**
 * @brief Automatically compute stretch_ratio to lock a sample of src_bpm to target_bpm.
 */
void p4_timestretch_set_bpm_warp(p4_timestretch_t *ts, float src_bpm, float target_bpm);

/**
 * @brief Seek playhead to normalized position [0.0 .. 1.0] and optionally start playback.
 */
void p4_timestretch_seek(p4_timestretch_t *ts, float norm_pos, bool start_playing);

/**
 * @brief Return current normalized playhead position [0.0 .. 1.0] for UI cursor display.
 */
float p4_timestretch_get_pos_norm(const p4_timestretch_t *ts);

/**
 * @brief Render frames of time-stretched / pitch-shifted audio (overwrites out).
 */
void p4_timestretch_process(p4_timestretch_t *ts, float *out, uint32_t frames);

#ifdef __cplusplus
}
#endif
