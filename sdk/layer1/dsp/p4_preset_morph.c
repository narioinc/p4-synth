#include "p4synth/p4_preset_morph.h"
#include <string.h>

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float apply_curve(p4_morph_curve_t c, float t)
{
    t = clamp01(t);
    switch (c) {
    case P4_MORPH_CURVE_SMOOTHSTEP:
        return t * t * (3.0f - 2.0f * t);
    case P4_MORPH_CURVE_EXP:
        return t * t;
    case P4_MORPH_CURVE_STEP:
        return (t < 0.5f) ? 0.0f : 1.0f;
    case P4_MORPH_CURVE_LINEAR:
    default:
        return t;
    }
}

void p4_morph_init(p4_preset_morph_t *m, uint8_t num_params)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    if (num_params < 1) num_params = 1;
    if (num_params > P4_MORPH_MAX_PARAMS) num_params = P4_MORPH_MAX_PARAMS;
    m->num_params = num_params;
}

void p4_morph_capture_scene(p4_preset_morph_t *m, uint8_t scene_idx, const float *params)
{
    if (!m || !params || scene_idx >= P4_MORPH_MAX_SCENES) return;
    memcpy(m->scenes[scene_idx], params, (size_t)m->num_params * sizeof(float));
}

void p4_morph_set_param_rule(p4_preset_morph_t *m, uint8_t param_idx, p4_morph_curve_t curve, bool locked)
{
    if (!m || param_idx >= m->num_params) return;
    m->curves[param_idx] = curve;
    m->locked[param_idx] = locked;
}

void p4_morph_eval_1d(const p4_preset_morph_t *m, float t, float *out_params)
{
    if (!m || !out_params) return;
    for (uint8_t i = 0; i < m->num_params; i++) {
        if (m->locked[i]) {
            out_params[i] = m->scenes[0][i];
        } else {
            float u = apply_curve(m->curves[i], t);
            out_params[i] = m->scenes[0][i] + u * (m->scenes[1][i] - m->scenes[0][i]);
        }
    }
}

void p4_morph_eval_xy(const p4_preset_morph_t *m, float x, float y, float *out_params)
{
    if (!m || !out_params) return;
    for (uint8_t i = 0; i < m->num_params; i++) {
        if (m->locked[i]) {
            out_params[i] = m->scenes[0][i];
        } else {
            float ux = apply_curve(m->curves[i], x);
            float uy = apply_curve(m->curves[i], y);
            float top = m->scenes[0][i] + ux * (m->scenes[1][i] - m->scenes[0][i]);
            float bot = m->scenes[2][i] + ux * (m->scenes[3][i] - m->scenes[2][i]);
            out_params[i] = top + uy * (bot - top);
        }
    }
}
