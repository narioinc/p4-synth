#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sequencer.h
 * @brief 8-Track Polyrhythmic Step Sequencer with Probability, Ratchets, Swing & P-Locks.
 *
 * Runs on Core 0 with per-track step lengths [1..64], Euclidean rhythm filling,
 * probability gating, sub-step ratchets [1..4], and up to 2 parameter locks/step.
 */

#define P4_SEQ_MAX_TRACKS 8
#define P4_SEQ_MAX_STEPS  64
#define P4_SEQ_MAX_PLOCKS 2

typedef struct {
    bool     enabled;
    uint16_t ctrl_id;
    float    value;
} p4_seq_plock_t;

typedef struct {
    bool           active;
    uint8_t        note;        /*!< MIDI note (0..127) */
    uint8_t        velocity;    /*!< 1..127 */
    uint8_t        gate_pct;    /*!< 10..100 (% of step length) */
    uint8_t        prob_pct;    /*!< 0..100 trigger probability */
    uint8_t        ratchet;     /*!< 1..4 sub-triggers per step */
    p4_seq_plock_t plocks[P4_SEQ_MAX_PLOCKS];
} p4_seq_step_t;

typedef struct {
    uint8_t       length;       /*!< Polyrhythmic step count (1..64, default 16) */
    uint8_t       channel;      /*!< Output MIDI channel (0..15) */
    bool          muted;
    uint8_t       cur_step;
    p4_seq_step_t steps[P4_SEQ_MAX_STEPS];
} p4_seq_track_t;

typedef void (*p4_seq_note_cb_t)(uint8_t track, bool on, uint8_t ch, uint8_t note, float vel, void *ctx);

typedef struct {
    float            bpm;
    float            swing;        /*!< 0.0 (straight) .. 0.40 (heavy swing on odd 16ths) */
    bool             running;
    uint64_t         last_step_us;
    uint32_t         global_step;
    uint32_t         rng;
    p4_seq_track_t   tracks[P4_SEQ_MAX_TRACKS];
    p4_seq_note_cb_t note_cb;
    void            *note_ctx;
} p4_sequencer_t;

/**
 * @brief Initialize an 8-track Elektron-style polyrhythmic step sequencer.
 */
void p4_seq_init(p4_sequencer_t *seq, float bpm, p4_seq_note_cb_t note_cb, void *ctx);

/**
 * @brief Start or stop sequencer playback.
 */
void p4_seq_set_running(p4_sequencer_t *seq, bool running);

/**
 * @brief Set tempo (40..240 BPM) and 16th-note swing (0.0..0.40).
 */
void p4_seq_set_tempo(p4_sequencer_t *seq, float bpm, float swing);

/**
 * @brief Set an individual track's polyrhythmic length (1..64) and MIDI channel (0..15).
 */
void p4_seq_config_track(p4_sequencer_t *seq, uint8_t track, uint8_t length, uint8_t channel);

/**
 * @brief Program a step on a track (note, velocity, probability %, ratchet count 1..4).
 */
void p4_seq_set_step(p4_sequencer_t *seq, uint8_t track, uint8_t step,
                     bool active, uint8_t note, uint8_t vel, uint8_t prob_pct, uint8_t ratchet);

/**
 * @brief Attach an Elektron-style Parameter Lock (p-lock) to a specific step.
 */
void p4_seq_set_plock(p4_sequencer_t *seq, uint8_t track, uint8_t step,
                      uint8_t slot, uint16_t ctrl_id, float value);

/**
 * @brief Populate a track using Bjorklund's Euclidean rhythm algorithm E(pulses, steps, rotation).
 */
void p4_seq_euclidean(p4_sequencer_t *seq, uint8_t track, uint8_t pulses, uint8_t steps,
                      uint8_t rotation, uint8_t note, uint8_t vel);

/**
 * @brief Advance sequencer clock (call every 2..5 ms on Core 0 with esp_timer_get_time()).
 */
void p4_seq_tick(p4_sequencer_t *seq, uint64_t now_us);

#ifdef __cplusplus
}
#endif
