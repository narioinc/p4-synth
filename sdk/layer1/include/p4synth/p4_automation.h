#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_automation.h
 * @brief Elektron-Style Parameter Locks (P-Locks) & Motion Sequencer.
 *
 * Manages up to P4_AUTO_MAX_LANES independent automation lanes across up to
 * P4_AUTO_MAX_STEPS steps. Each step can either be unlocked (falls back to the
 * track's live base parameter value) or locked to an exact normalized value
 * [0.0 .. 1.0]. Supports smooth linear interpolation between locked steps for
 * continuous CC/knob motion recording, overdub recording, and single-level undo.
 */

#define P4_AUTO_MAX_LANES 16
#define P4_AUTO_MAX_STEPS 64

typedef struct {
    uint16_t param_id;                         /*!< Target control/parameter ID */
    uint8_t  length;                           /*!< Active step length [1 .. 64] */
    bool     smooth;                           /*!< True = linear interpolation between locked steps; false = stepped p-lock */
    bool     muted;                            /*!< Temporarily bypass lane without erasing locks */
    float    base_value;                       /*!< Fallback parameter value when current step is unlocked */
    uint64_t lock_mask;                        /*!< Bitmask of locked steps (bit s = step s locked) */
    float    values[P4_AUTO_MAX_STEPS];        /*!< Locked values per step [0.0 .. 1.0] */
    uint64_t undo_mask;                        /*!< Single-level undo snapshot of lock_mask */
    float    undo_values[P4_AUTO_MAX_STEPS];   /*!< Single-level undo snapshot of values */
} p4_auto_lane_t;

typedef struct {
    p4_auto_lane_t lanes[P4_AUTO_MAX_LANES];
    uint8_t        num_lanes;
    bool           record_armed;               /*!< When true, live knob turns write into the current step */
} p4_automation_t;

/**
 * @brief Initialize an empty parameter-lock / motion sequencer engine.
 */
void p4_auto_init(p4_automation_t *a);

/**
 * @brief Bind a new automation lane to a parameter ID.
 *
 * @param a           Automation engine instance.
 * @param param_id    Control/parameter ID to automate.
 * @param length      Pattern step count [1 .. 64].
 * @param base_value  Default unlocked parameter value [0.0 .. 1.0].
 * @param smooth      True for interpolated motion lane, false for stepped Elektron p-locks.
 * @return Lane index [0 .. P4_AUTO_MAX_LANES-1], or -1 if full.
 */
int p4_auto_add_lane(p4_automation_t *a, uint16_t param_id, uint8_t length, float base_value, bool smooth);

/**
 * @brief Lock a specific step in a lane to a value (automatically snapshots undo buffer).
 */
void p4_auto_set_lock(p4_automation_t *a, int lane_idx, uint8_t step, float value);

/**
 * @brief Remove the parameter lock on a specific step (returns that step to base_value).
 */
void p4_auto_clear_lock(p4_automation_t *a, int lane_idx, uint8_t step);

/**
 * @brief Clear all locks on a lane (undoable via p4_auto_undo_lane).
 */
void p4_auto_clear_lane(p4_automation_t *a, int lane_idx);

/**
 * @brief Restore the previous undo snapshot for a lane.
 */
void p4_auto_undo_lane(p4_automation_t *a, int lane_idx);

/**
 * @brief Feed a live knob/fader/MIDI movement; if record_armed, writes a lock at current_step.
 */
void p4_auto_record_live(p4_automation_t *a, uint16_t param_id, uint8_t current_step, float value);

/**
 * @brief Evaluate the effective parameter value for a lane at (step + step_frac [0.0..1.0)).
 */
float p4_auto_eval(const p4_automation_t *a, int lane_idx, uint8_t step, float step_frac);

#ifdef __cplusplus
}
#endif
