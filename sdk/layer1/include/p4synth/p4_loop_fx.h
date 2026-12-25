#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_loop_fx.h
 * @brief Performance Loop & Playback FX: Ping-Pong, Beat-Repeat Stutter, Tape-Stop & Touch Scrub.
 *
 * Provides interactive performance FX that operate directly on any stereo bus
 * (Beat-Repeat stutter roll synced to BPM + Tape-Stop / Vinyl Brake deceleration)
 * plus a Ping-Pong & inertia-smoothed Touch Waveform Scrubber for PSRAM samples.
 */

#define P4_STUTTER_BUF_FRAMES 24576 /* 512 ms stereo capture @ 48 kHz (covers 1/4 note down to 117 BPM) */

typedef enum {
    P4_STUTTER_OFF = 0,
    P4_STUTTER_1_4,          /*!< Quarter-note repeat */
    P4_STUTTER_1_8,          /*!< Eighth-note repeat */
    P4_STUTTER_1_16,         /*!< Sixteenth-note repeat */
    P4_STUTTER_1_32,         /*!< 32nd-note glitch roll */
    P4_STUTTER_1_64,         /*!< 64th-note metallic buzz roll */
} p4_stutter_div_t;

typedef struct {
    float            sample_rate;
    float            bpm;
    /* BPM-Synced Beat-Repeat / Stutter Roll (PSRAM-backed stereo ring) */
    float           *stut_l;
    float           *stut_r;
    uint32_t         stut_wr;
    uint32_t         stut_rd;
    uint32_t         stut_len;
    p4_stutter_div_t stutter_div;
    bool             stutter_active;
    /* Tape-Stop / Vinyl Brake */
    bool             tape_stop;
    float            tape_speed;       /*!< 1.0 = normal -> 0.0 = stopped */
    float            tape_brake_rate;  /*!< Per-sample deceleration coefficient */
    double           tape_read_pos;
    /* Ping-Pong & Touch Scrub Sample Cursor */
    bool             ping_pong;
    int8_t           pp_dir;           /*!< +1 forward, -1 backward */
    bool             scrub_active;
    float            scrub_target;     /*!< Normalized touch position [0.0 .. 1.0] */
    float            scrub_pos;        /*!< Inertia-smoothed normalized position */
    float            scrub_vel;
} p4_loop_fx_t;

/**
 * @brief Initialize performance loop FX and allocate PSRAM stereo stutter buffer.
 */
bool p4_loop_fx_init(p4_loop_fx_t *fx, float sample_rate);

/**
 * @brief Free PSRAM stutter buffer owned by fx.
 */
void p4_loop_fx_free(p4_loop_fx_t *fx);

/**
 * @brief Update master tempo for BPM-synced Beat-Repeat stutter divisions.
 */
void p4_loop_fx_set_bpm(p4_loop_fx_t *fx, float bpm);

/**
 * @brief Engage or release BPM-synced Beat-Repeat stutter roll (P4_STUTTER_OFF disables).
 */
void p4_loop_fx_set_stutter(p4_loop_fx_t *fx, p4_stutter_div_t div);

/**
 * @brief Engage or release Vinyl/Tape-Stop deceleration brake (brake_ms = 80..1200 ms).
 */
void p4_loop_fx_set_tape_stop(p4_loop_fx_t *fx, bool engage, float brake_ms);

/**
 * @brief Feed touch waveform scrub position [0.0 .. 1.0] (active=false releases back to normal playback).
 */
void p4_loop_fx_set_scrub(p4_loop_fx_t *fx, bool active, float norm_pos);

/**
 * @brief Render scrubbed or ping-pong mono sample audio into out (additive) when active.
 */
void p4_loop_fx_render_scrub_add(p4_loop_fx_t *fx, const float *pcm, uint32_t num_frames,
                                 float *out_l, float *out_r, uint32_t frames);

/**
 * @brief Process stereo bus in-place through Beat-Repeat Stutter and Tape-Stop Vinyl Brake (Core 1 safe).
 */
void p4_loop_fx_process_bus(p4_loop_fx_t *fx, float *left, float *right, uint32_t frames);

#ifdef __cplusplus
}
#endif
