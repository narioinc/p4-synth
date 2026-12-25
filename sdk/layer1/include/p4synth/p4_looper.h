#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_looper.h
 * @brief 4-Track Beat-Synced Stereo Audio Looper in 32 MB PSRAM with Undo & FX.
 *
 * First recorded track locks master_length; subsequent tracks quantize to it.
 * Supports overdub with single-level undo, mute, reverse, and half-speed playback.
 */

#define P4_LOOPER_MAX_TRACKS 4

typedef enum {
    P4_LOOP_EMPTY = 0,
    P4_LOOP_RECORDING,
    P4_LOOP_PLAYING,
    P4_LOOP_OVERDUBBING,
    P4_LOOP_MUTED,
} p4_loop_state_t;

typedef struct {
    int16_t        *buf;         /* Interleaved stereo int16 in 32 MB PSRAM */
    int16_t        *undo_buf;    /* Previous overdub snapshot in PSRAM */
    uint32_t        max_frames;
    uint32_t        length;      /* Recorded loop length in stereo frames */
    float           play_pos;
    p4_loop_state_t state;
    float           volume;      /* 0.0 .. 1.0 */
    bool            reverse;
    bool            half_speed;
    bool            has_undo;
} p4_loop_track_t;

typedef struct {
    p4_loop_track_t tracks[P4_LOOPER_MAX_TRACKS];
    uint32_t        sample_rate;
    uint32_t        master_length; /* First recorded loop sets beat-sync length */
} p4_looper_t;

/**
 * @brief Allocate 4 stereo audio looper tracks in 32 MB PSRAM.
 *        Example: max_seconds = 10 @ 48 kHz = ~1.92 MB per track (with undo).
 */
bool p4_looper_init(p4_looper_t *lp, uint32_t sample_rate, uint32_t max_seconds);

/** @brief Toggle EMPTY -> RECORDING -> PLAYING <-> OVERDUBBING on track_idx [0..3]. */
void p4_looper_rec_toggle(p4_looper_t *lp, uint8_t track_idx);
/** @brief Toggle mute state on track_idx without losing recorded audio. */
void p4_looper_mute_toggle(p4_looper_t *lp, uint8_t track_idx);
/** @brief Erase track_idx and reset master_length if all tracks are empty. */
void p4_looper_clear(p4_looper_t *lp, uint8_t track_idx);
/** @brief Restore previous overdub snapshot on track_idx (when has_undo is true). */
void p4_looper_undo(p4_looper_t *lp, uint8_t track_idx);
/** @brief Configure reverse, half-speed octave-down, and linear volume [0..1] on track_idx. */
void p4_looper_set_fx(p4_looper_t *lp, uint8_t track_idx, bool reverse, bool half_speed, float volume);

/**
 * @brief Core 1 real-time block processor: records/overdubs input and mixes all active tracks.
 */
void p4_looper_process_block(p4_looper_t *lp,
                             const float *in_l, const float *in_r,
                             float *out_l, float *out_r,
                             size_t n);

#ifdef __cplusplus
}
#endif
