#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_velocity.h
 * @brief Layer 1 SDK Velocity Tracking, Response Curves & Multi-Destination Modulation (RT-Safe).
 *
 * Header-only inline DSP helpers usable on both ESP32-P4 (Core 1 RT audio) and
 * Emscripten WASM builds with zero dynamic allocation or Flash LUT dependencies.
 */

typedef enum {
    P4_VEL_CURVE_LINEAR = 0, /*!< 1:1 linear response */
    P4_VEL_CURVE_SOFT   = 1, /*!< Concave (boosts light taps — ideal for sensitive finger drumming) */
    P4_VEL_CURVE_HARD   = 2, /*!< Convex (wide dynamic range, expressive ghost notes) */
    P4_VEL_CURVE_SCURVE = 3, /*!< Smoothstep S-curve (tight ghost notes + strong accents) */
    P4_VEL_CURVE_FIXED  = 4, /*!< MPC "Full Level" (always 1.0 regardless of hit force) */
    P4_VEL_CURVE_COUNT  = 5,
} p4_vel_curve_t;

typedef struct {
    p4_vel_curve_t curve;       /*!< Active response curve */
    float          depth;       /*!< Velocity tracking depth 0.0 (fixed) .. 1.0 (full dynamic) */
    float          tone_mod;    /*!< Velocity -> tone/filter brightness modulation 0.0 .. 1.0 */
    float          min_gain;    /*!< Minimum audible gain floor for softest hits (default 0.06) */
    uint8_t        last_midi;   /*!< Last incoming MIDI velocity (0..127) for UI readout */
    float          last_shaped; /*!< Last shaped velocity (0..1) for UI meter & timbre mod */
} p4_vel_tracker_t;

static inline const char *p4_vel_curve_name(p4_vel_curve_t c)
{
    switch (c) {
    case P4_VEL_CURVE_LINEAR: return "LIN";
    case P4_VEL_CURVE_SOFT:   return "SOFT";
    case P4_VEL_CURVE_HARD:   return "HARD";
    case P4_VEL_CURVE_SCURVE: return "S-CRV";
    case P4_VEL_CURVE_FIXED:  return "FULL";
    default:                  return "LIN";
    }
}

static inline void p4_vel_init(p4_vel_tracker_t *vt)
{
    if (!vt) return;
    vt->curve       = P4_VEL_CURVE_LINEAR;
    vt->depth       = 0.85f;
    vt->tone_mod    = 0.50f;
    vt->min_gain    = 0.06f;
    vt->last_midi   = 0;
    vt->last_shaped = 0.0f;
}

static inline float p4_vel_clamp01(float x)
{
    return (x < 0.0f) ? 0.0f : ((x > 1.0f) ? 1.0f : x);
}

/**
 * @brief Apply the selected velocity curve to a normalized [0..1] velocity.
 */
static inline float p4_vel_apply_curve(float vel01, p4_vel_curve_t curve)
{
    float v = p4_vel_clamp01(vel01);
    switch (curve) {
    case P4_VEL_CURVE_SOFT: {
        float inv = 1.0f - v;
        return 1.0f - inv * inv;
    }
    case P4_VEL_CURVE_HARD:
        return v * v;
    case P4_VEL_CURVE_SCURVE:
        return v * v * (3.0f - 2.0f * v);
    case P4_VEL_CURVE_FIXED:
        return 1.0f;
    case P4_VEL_CURVE_LINEAR:
    default:
        return v;
    }
}

/**
 * @brief Process an incoming velocity [0..1], updating live tracker state and returning
 *        the effective amplitude gain in [min_gain .. 1.0].
 */
static inline float p4_vel_process(p4_vel_tracker_t *vt, float raw_vel01)
{
    float raw = p4_vel_clamp01(raw_vel01);
    if (!vt) return raw;

    int m = (int)(raw * 127.0f + 0.5f);
    if (m < 1 && raw > 0.0f) m = 1;
    if (m > 127) m = 127;
    vt->last_midi = (uint8_t)m;

    float curved = p4_vel_apply_curve(raw, vt->curve);
    float d = p4_vel_clamp01(vt->depth);
    float floor_g = p4_vel_clamp01(vt->min_gain);
    float shaped = (1.0f - d) + d * curved;
    vt->last_shaped = shaped;

    return floor_g + (1.0f - floor_g) * shaped;
}

/**
 * @brief Modulate a [0..1] timbre parameter (tone, filter cutoff, punch) from shaped velocity.
 *        Centered around 0.65 so soft hits warm/darken and hard hits brighten/open.
 */
static inline float p4_vel_modulate(float base01, float shaped01, float mod_amt)
{
    float delta = (shaped01 - 0.65f) * p4_vel_clamp01(mod_amt);
    return p4_vel_clamp01(base01 + delta);
}

/**
 * @brief Convert touchscreen vertical hit position inside a pad rect into velocity [min_vel .. 1.0].
 *        Top edge = soft ghost note (min_vel), bottom edge = full hit (1.0).
 */
static inline float p4_vel_from_touch_y(int touch_y, int rect_y, int rect_h, float min_vel)
{
    if (rect_h <= 1) return 1.0f;
    float norm = (float)(touch_y - rect_y) / (float)rect_h;
    norm = p4_vel_clamp01(norm);
    float lo = p4_vel_clamp01(min_vel);
    return lo + (1.0f - lo) * norm;
}

#ifdef __cplusplus
}
#endif
