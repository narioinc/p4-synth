#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_fm_ops.h
 * @brief 6-Operator DX-Style Phase-Modulation (FM) Synthesis Engine.
 *
 * Implements a 6-operator phase-modulation voice with 32 classic DX7-compatible
 * routing algorithms (plus optional custom 6x6 modulation matrix), 4-stage DX
 * rate/level envelopes per operator, velocity sensitivity, keyboard rate/level
 * scaling, and operator-6 self-feedback (2-sample averaged to suppress Nyquist
 * limit-cycle oscillation). Uses IRAM fast sine LUT (p4_fast_sin_ph32).
 */

#define P4_FM_NUM_OPS        6
#define P4_FM_NUM_ALGORITHMS 32

typedef enum {
    P4_FM_ENV_OFF = 0,
    P4_FM_ENV_SEG0,          /*!< Attack segment: current -> level[0] at rate[0] */
    P4_FM_ENV_SEG1,          /*!< Decay 1 segment: level[0] -> level[1] at rate[1] */
    P4_FM_ENV_SEG2,          /*!< Decay 2 / Sustain target: level[1] -> level[2] at rate[2] */
    P4_FM_ENV_SUSTAIN,       /*!< Holds level[2] until note_off */
    P4_FM_ENV_RELEASE,       /*!< Release segment: current -> level[3] (0) at rate[3] */
} p4_fm_env_stage_t;

typedef struct {
    float ratio;             /*!< Frequency ratio relative to note pitch (e.g., 1.0, 2.0, 3.5, 0.5) */
    float detune_hz;         /*!< Fine additive frequency offset in Hz [-10.0 .. +10.0] */
    float fixed_hz;          /*!< If > 0.0f, operator ignores note pitch and oscillates at fixed_hz */
    float output_level;      /*!< Operator amplitude / modulation index [0.0 .. 1.0] */
    float vel_sens;          /*!< Velocity sensitivity [0.0 .. 1.0] */
    float key_scale;         /*!< Keyboard level scaling across MIDI notes [-1.0 .. +1.0] */
    float rates[4];          /*!< Envelope segment durations in seconds [0.001 .. 10.0] */
    float levels[4];         /*!< Envelope target levels [0.0 .. 1.0] (levels[2]=sustain, levels[3]=0) */
} p4_fm_op_param_t;

typedef struct {
    uint8_t          algorithm;      /*!< Routing algorithm index [0 .. 31] (DX7-style numbering 0=Alg1) */
    float            feedback;       /*!< Self-feedback amount on feedback operator [0.0 .. 1.0] */
    float            mod_wheel;      /*!< Global modulator scaling [0.0 .. 1.0] */
    bool             use_custom_mat; /*!< When true, uses custom_mod[dst][src] instead of algorithm */
    float            custom_mod[P4_FM_NUM_OPS][P4_FM_NUM_OPS]; /*!< Custom phase-mod depth matrix */
    uint8_t          custom_carriers;/*!< Bitmask of carrier operators (bit 0 = Op1 .. bit 5 = Op6) */
    p4_fm_op_param_t op[P4_FM_NUM_OPS];
} p4_fm_patch_t;

typedef struct {
    uint32_t          phase;         /*!< 32-bit unsigned phase accumulator */
    uint32_t          phase_inc;     /*!< Per-sample phase increment */
    float             env_val;       /*!< Current envelope value [0.0 .. 1.0] */
    float             env_inc;       /*!< Per-sample linear ramp increment */
    p4_fm_env_stage_t env_stage;     /*!< Current DX 4-stage envelope state */
    float             out_prev;      /*!< Previous sample output (for 2-sample feedback averaging) */
    float             out_prev2;     /*!< 2-samples-ago output */
    float             vel_gain;      /*!< Precomputed velocity + key-scale gain */
} p4_fm_op_state_t;

typedef struct {
    float            sample_rate;
    bool             active;
    uint8_t          note;
    float            freq_hz;
    p4_fm_patch_t    patch;
    p4_fm_op_state_t op[P4_FM_NUM_OPS];
} p4_fm_voice_t;

/**
 * @brief Initialize a 6-operator FM voice with a classic Electric Piano default patch.
 */
void p4_fm_voice_init(p4_fm_voice_t *v, float sample_rate);

/**
 * @brief Load a built-in classic 6-operator FM preset (0=E-Piano, 1=FM Bass, 2=Tubular Bell, 3=Brass, 4=Organ, 5=Crystal Pad).
 */
void p4_fm_patch_preset(p4_fm_patch_t *patch, uint8_t preset_idx);

/**
 * @brief Apply a patch to an active or idle FM voice (updates ratios/levels/algorithm smoothly).
 */
void p4_fm_voice_set_patch(p4_fm_voice_t *v, const p4_fm_patch_t *patch);

/**
 * @brief Trigger note-on on an FM voice (resets operator phases for crisp attack and starts envelopes).
 *
 * @param v         FM voice instance.
 * @param midi_note MIDI note number [0 .. 127].
 * @param velocity  Normalized velocity [0.0 .. 1.0].
 */
void p4_fm_voice_note_on(p4_fm_voice_t *v, uint8_t midi_note, float velocity);

/**
 * @brief Trigger note-off, transitioning all 6 operator envelopes into their release stage.
 */
void p4_fm_voice_note_off(p4_fm_voice_t *v);

/**
 * @brief Render one mono audio block from the 6-operator FM voice (accumulates into out).
 *
 * @param v       FM voice instance.
 * @param out     Destination mono float buffer (samples are ADDED to existing contents).
 * @param frames  Number of frames to render.
 */
void p4_fm_voice_render_add(p4_fm_voice_t *v, float *out, uint32_t frames);

#ifdef __cplusplus
}
#endif
