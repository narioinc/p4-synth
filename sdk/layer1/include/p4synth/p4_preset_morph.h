#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_preset_morph.h
 * @brief Macro Scene Snapshot & 2D Bilinear X/Y Patch Morphing Engine.
 *
 * Captures up to 4 complete synth parameter snapshots (Scenes A, B, C, D) and
 * interpolates smoothly between them in 1D (fader crossfade A <-> B) or 2D
 * (7" touch X/Y pad across corners A=TL, B=TR, C=BL, D=BR). Supports per-parameter
 * morph curves (linear, log, exp, step/snap) and lock flags to exclude parameters
 * such as tuning or master volume from morphing.
 */

#define P4_MORPH_MAX_PARAMS 64
#define P4_MORPH_MAX_SCENES 4

typedef enum {
    P4_MORPH_CURVE_LINEAR = 0, /*!< Straight linear blend */
    P4_MORPH_CURVE_SMOOTHSTEP, /*!< S-curve 3t^2 - 2t^3 (slow near scene corners) */
    P4_MORPH_CURVE_EXP,        /*!< Exponential swell (stays near A until late in travel) */
    P4_MORPH_CURVE_STEP,       /*!< Discrete snap at 50% (ideal for waveform/mode selectors) */
} p4_morph_curve_t;

typedef struct {
    uint8_t          num_params;
    float            scenes[P4_MORPH_MAX_SCENES][P4_MORPH_MAX_PARAMS];
    p4_morph_curve_t curves[P4_MORPH_MAX_PARAMS];
    bool             locked[P4_MORPH_MAX_PARAMS]; /*!< Locked params hold Scene A value */
} p4_preset_morph_t;

/**
 * @brief Initialize a preset morpher for num_params continuous parameters [1 .. 64].
 */
void p4_morph_init(p4_preset_morph_t *m, uint8_t num_params);

/**
 * @brief Capture a parameter array into one of the 4 scene slots (0=A, 1=B, 2=C, 3=D).
 */
void p4_morph_capture_scene(p4_preset_morph_t *m, uint8_t scene_idx, const float *params);

/**
 * @brief Configure morph curve and lock flag for a specific parameter index.
 */
void p4_morph_set_param_rule(p4_preset_morph_t *m, uint8_t param_idx, p4_morph_curve_t curve, bool locked);

/**
 * @brief 1D linear/curved morph between Scene A (t=0.0) and Scene B (t=1.0).
 */
void p4_morph_eval_1d(const p4_preset_morph_t *m, float t, float *out_params);

/**
 * @brief 2D bilinear X/Y morph across 4 corner scenes: A(0,0), B(1,0), C(0,1), D(1,1).
 */
void p4_morph_eval_xy(const p4_preset_morph_t *m, float x, float y, float *out_params);

#ifdef __cplusplus
}
#endif
