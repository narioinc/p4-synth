#include "p4synth/p4_fm_ops.h"
#include "p4synth/p4_fastmath.h"
#include <string.h>
#include <math.h>

/*
 * Compact representation of all 32 classic DX7 6-operator routing algorithms.
 * Operators are indexed 0..5 (corresponding to DX Op1..Op6, evaluated 5 -> 0).
 * mod_mask[dst] is a 6-bit mask of source operators modulating operator dst.
 * carriers is a 6-bit mask of operators summed to the voice audio output.
 * fb_op is the operator index (0..5) receiving self-feedback.
 */
typedef struct {
    uint8_t mod_mask[P4_FM_NUM_OPS];
    uint8_t carriers;
    uint8_t fb_op;
} fm_alg_desc_t;

#define B(op) (1U << (op))

static const fm_alg_desc_t s_algs[P4_FM_NUM_ALGORITHMS] = {
    /* Alg 1:  (6->5->4->3) + (2->1) -> carriers 0,2 */
    { { B(1), 0, B(3), B(4), B(5), 0 }, B(0)|B(2), 5 },
    /* Alg 2:  (6->5->4->3) + (2(fb)->1) */
    { { B(1), 0, B(3), B(4), B(5), 0 }, B(0)|B(2), 1 },
    /* Alg 3:  (6->5->4) + (3->2->1) */
    { { B(1), B(2), 0, B(4), B(5), 0 }, B(0)|B(3), 5 },
    /* Alg 4:  (6->5->4) + (3->2->1) w/ fb on 6 */
    { { B(1), B(2), 0, B(4), B(5), 0 }, B(0)|B(3), 5 },
    /* Alg 5:  (6->5) + (4->3) + (2->1) — Classic E-Piano! */
    { { B(1), 0, B(3), 0, B(5), 0 }, B(0)|B(2)|B(4), 5 },
    /* Alg 6:  (6->5) + (4->3) + (2->1) */
    { { B(1), 0, B(3), 0, B(5), 0 }, B(0)|B(2)|B(4), 5 },
    /* Alg 7:  ((6->5)+4 -> 3) + (2->1) */
    { { B(1), 0, B(3)|B(4), 0, B(5), 0 }, B(0)|B(2), 5 },
    /* Alg 8:  ((6->5)+4 -> 3) + (2->1), fb=3 */
    { { B(1), 0, B(3)|B(4), 0, B(5), 0 }, B(0)|B(2), 3 },
    /* Alg 9:  ((6->5)+4 -> 3) + (2(fb)->1) */
    { { B(1), 0, B(3)|B(4), 0, B(5), 0 }, B(0)|B(2), 1 },
    /* Alg 10: (6+5->4) + (3->2->1), fb=2 */
    { { B(1), B(2), 0, B(4)|B(5), 0, 0 }, B(0)|B(3), 2 },
    /* Alg 11: (6+5->4) + (3->2->1), fb=5 */
    { { B(1), B(2), 0, B(4)|B(5), 0, 0 }, B(0)|B(3), 5 },
    /* Alg 12: (6+5+4->3) + (2(fb)->1) */
    { { B(1), 0, B(3)|B(4)|B(5), 0, 0, 0 }, B(0)|B(2), 1 },
    /* Alg 13: (6+5+4->3) + (2->1), fb=5 */
    { { B(1), 0, B(3)|B(4)|B(5), 0, 0, 0 }, B(0)|B(2), 5 },
    /* Alg 14: ((6+5)->4->3) + (2->1) */
    { { B(1), 0, B(3), B(4)|B(5), 0, 0 }, B(0)|B(2), 5 },
    /* Alg 15: ((6+5)->4->3) + (2(fb)->1) */
    { { B(1), 0, B(3), B(4)|B(5), 0, 0 }, B(0)|B(2), 1 },
    /* Alg 16: ((6->5) + (4->3) + 2) -> 1 (Classic FM Bass!) */
    { { B(1)|B(2)|B(4), 0, B(3), 0, B(5), 0 }, B(0), 5 },
    /* Alg 17: ((6->5) + (4->3) + 2(fb)) -> 1 */
    { { B(1)|B(2)|B(4), 0, B(3), 0, B(5), 0 }, B(0), 1 },
    /* Alg 18: ((6->5->4) + 3 + 2) -> 1 */
    { { B(1)|B(2)|B(3), 0, 0, B(4), B(5), 0 }, B(0), 2 },
    /* Alg 19: (6->5, 6->4) + (3->2->1) */
    { { B(1), B(2), 0, B(5), B(5), 0 }, B(0)|B(3)|B(4), 5 },
    /* Alg 20: (6+5->4) + (3->2, 3->1) */
    { { B(2), B(2), 0, B(4)|B(5), 0, 0 }, B(0)|B(1)|B(3), 2 },
    /* Alg 21: (6->5, 6->4) + (3->2, 3->1) */
    { { B(2), B(2), 0, B(5), B(5), 0 }, B(0)|B(1)|B(3)|B(4), 2 },
    /* Alg 22: (6->5, 6->4, 6->3) + (2->1) */
    { { B(1), 0, B(5), B(5), B(5), 0 }, B(0)|B(2)|B(3)|B(4), 5 },
    /* Alg 23: (6->5, 6->4) + (3->2) + 1 */
    { { 0, B(2), 0, B(5), B(5), 0 }, B(0)|B(1)|B(3)|B(4), 5 },
    /* Alg 24: (6->5, 6->4, 6->3) + 2 + 1 */
    { { 0, 0, B(5), B(5), B(5), 0 }, B(0)|B(1)|B(2)|B(3)|B(4), 5 },
    /* Alg 25: (6->5, 6->4) + 3 + 2 + 1 */
    { { 0, 0, 0, B(5), B(5), 0 }, B(0)|B(1)|B(2)|B(3)|B(4), 5 },
    /* Alg 26: (6+5->4) + (3->2) + 1 */
    { { 0, B(2), 0, B(4)|B(5), 0, 0 }, B(0)|B(1)|B(3), 5 },
    /* Alg 27: (6+5->4) + (3->2) + 1, fb=2 */
    { { 0, B(2), 0, B(4)|B(5), 0, 0 }, B(0)|B(1)|B(3), 2 },
    /* Alg 28: (6->5->4->3) + 2 + 1 */
    { { 0, 0, B(3), B(4), B(5), 0 }, B(0)|B(1)|B(2), 4 },
    /* Alg 29: (6->5) + (4->3) + 2 + 1 */
    { { 0, 0, B(3), 0, B(5), 0 }, B(0)|B(1)|B(2)|B(4), 5 },
    /* Alg 30: (6->5->4) + 3 + 2 + 1 */
    { { 0, 0, 0, B(4), B(5), 0 }, B(0)|B(1)|B(2)|B(3), 4 },
    /* Alg 31: (6->5) + 4 + 3 + 2 + 1 */
    { { 0, 0, 0, 0, B(5), 0 }, B(0)|B(1)|B(2)|B(3)|B(4), 5 },
    /* Alg 32: 6 + 5 + 4 + 3 + 2 + 1 (Pure 6-partial additive organ!) */
    { { 0, 0, 0, 0, 0, 0 }, B(0)|B(1)|B(2)|B(3)|B(4)|B(5), 5 },
};

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static void update_op_increments(p4_fm_voice_t *v)
{
    const double scale = 4294967296.0 / (double)v->sample_rate;
    for (int i = 0; i < P4_FM_NUM_OPS; i++) {
        const p4_fm_op_param_t *op = &v->patch.op[i];
        float f = (op->fixed_hz > 0.0f) ? op->fixed_hz : (v->freq_hz * op->ratio + op->detune_hz);
        if (f < 0.0f) f = 0.0f;
        if (f > v->sample_rate * 0.48f) f = v->sample_rate * 0.48f;
        v->op[i].phase_inc = (uint32_t)(f * scale);
    }
}

static void start_env_segment(p4_fm_op_state_t *st, float target, float dur_s, float sr, p4_fm_env_stage_t next_stage)
{
    if (dur_s < 0.001f) dur_s = 0.001f;
    float samples = dur_s * sr;
    st->env_inc = (target - st->env_val) / samples;
    st->env_stage = next_stage;
}

void p4_fm_patch_preset(p4_fm_patch_t *patch, uint8_t preset_idx)
{
    if (!patch) return;
    memset(patch, 0, sizeof(*patch));

    for (int i = 0; i < P4_FM_NUM_OPS; i++) {
        patch->op[i].ratio = 1.0f;
        patch->op[i].output_level = 0.0f;
        patch->op[i].vel_sens = 0.5f;
        patch->op[i].rates[0] = 0.005f;
        patch->op[i].rates[1] = 0.30f;
        patch->op[i].rates[2] = 0.80f;
        patch->op[i].rates[3] = 0.35f;
        patch->op[i].levels[0] = 1.0f;
        patch->op[i].levels[1] = 0.6f;
        patch->op[i].levels[2] = 0.0f;
        patch->op[i].levels[3] = 0.0f;
    }

    switch (preset_idx % 6U) {
    case 0: /* Classic DX E-Piano (Alg 5: 2->1, 4->3, 6->5) */
        patch->algorithm = 4;
        patch->feedback = 0.35f;
        patch->op[0].ratio = 1.0f;  patch->op[0].output_level = 0.90f; patch->op[0].rates[2] = 2.5f;
        patch->op[1].ratio = 14.0f; patch->op[1].output_level = 0.32f; patch->op[1].rates[1] = 0.12f; patch->op[1].levels[1] = 0.0f;
        patch->op[2].ratio = 1.0f;  patch->op[2].detune_hz = 0.8f; patch->op[2].output_level = 0.80f; patch->op[2].rates[2] = 2.0f;
        patch->op[3].ratio = 1.0f;  patch->op[3].output_level = 0.55f; patch->op[3].rates[1] = 0.45f; patch->op[3].levels[1] = 0.15f;
        patch->op[4].ratio = 1.0f;  patch->op[4].detune_hz = -0.8f; patch->op[4].output_level = 0.65f;
        patch->op[5].ratio = 1.0f;  patch->op[5].output_level = 0.40f;
        break;
    case 1: /* Solid FM Bass (Alg 16) */
        patch->algorithm = 15;
        patch->feedback = 0.55f;
        patch->op[0].ratio = 1.0f; patch->op[0].output_level = 1.0f; patch->op[0].levels[2] = 0.7f; patch->op[0].rates[3] = 0.12f;
        patch->op[1].ratio = 1.0f; patch->op[1].output_level = 0.75f; patch->op[1].rates[1] = 0.18f; patch->op[1].levels[1] = 0.25f; patch->op[1].levels[2] = 0.2f;
        patch->op[2].ratio = 2.0f; patch->op[2].output_level = 0.55f; patch->op[2].rates[1] = 0.10f; patch->op[2].levels[1] = 0.1f;
        patch->op[3].ratio = 0.5f; patch->op[3].output_level = 0.45f;
        break;
    case 2: /* Tubular Bell (Alg 5, inharmonic 3.5x ratios) */
        patch->algorithm = 4;
        patch->feedback = 0.25f;
        patch->op[0].ratio = 1.0f;  patch->op[0].output_level = 0.9f; patch->op[0].rates[2] = 3.5f; patch->op[0].rates[3] = 1.5f;
        patch->op[1].ratio = 3.5f;  patch->op[1].output_level = 0.85f; patch->op[1].rates[1] = 0.9f; patch->op[1].levels[1] = 0.1f;
        patch->op[2].ratio = 2.0f;  patch->op[2].output_level = 0.55f; patch->op[2].rates[2] = 2.2f;
        patch->op[3].ratio = 7.07f; patch->op[3].output_level = 0.50f; patch->op[3].rates[1] = 0.4f; patch->op[3].levels[1] = 0.0f;
        break;
    case 3: /* Poly FM Brass (Alg 22) */
        patch->algorithm = 21;
        patch->feedback = 0.72f;
        for (int i = 0; i < 6; i++) {
            patch->op[i].rates[0] = 0.045f;
            patch->op[i].levels[2] = 0.82f;
            patch->op[i].rates[3] = 0.18f;
        }
        patch->op[0].ratio = 1.0f; patch->op[0].output_level = 0.85f;
        patch->op[1].ratio = 1.0f; patch->op[1].output_level = 0.65f;
        patch->op[2].ratio = 1.0f; patch->op[2].detune_hz = 1.1f; patch->op[2].output_level = 0.70f;
        patch->op[3].ratio = 1.0f; patch->op[3].detune_hz = -1.1f; patch->op[3].output_level = 0.70f;
        patch->op[5].ratio = 1.0f; patch->op[5].output_level = 0.75f;
        break;
    case 4: /* Drawbar FM Organ (Alg 32 — all 6 carriers) */
        patch->algorithm = 31;
        patch->feedback = 0.15f;
        {
            const float ratios[6] = { 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f };
            const float lvls[6]   = { 0.75f, 0.90f, 0.45f, 0.65f, 0.35f, 0.30f };
            for (int i = 0; i < 6; i++) {
                patch->op[i].ratio = ratios[i];
                patch->op[i].output_level = lvls[i];
                patch->op[i].rates[0] = 0.004f;
                patch->op[i].levels[2] = 1.0f;
                patch->op[i].rates[3] = 0.04f;
            }
        }
        break;
    default: /* Crystal Shimmer Pad (Alg 19) */
        patch->algorithm = 18;
        patch->feedback = 0.30f;
        for (int i = 0; i < 6; i++) {
            patch->op[i].rates[0] = 0.65f;
            patch->op[i].levels[2] = 0.85f;
            patch->op[i].rates[3] = 1.20f;
        }
        patch->op[0].ratio = 1.0f; patch->op[0].output_level = 0.80f;
        patch->op[1].ratio = 2.0f; patch->op[1].output_level = 0.40f;
        patch->op[2].ratio = 3.0f; patch->op[2].output_level = 0.30f;
        patch->op[3].ratio = 1.0f; patch->op[3].detune_hz = 1.5f; patch->op[3].output_level = 0.65f;
        patch->op[4].ratio = 2.0f; patch->op[4].detune_hz = -1.5f; patch->op[4].output_level = 0.50f;
        patch->op[5].ratio = 5.0f; patch->op[5].output_level = 0.35f;
        break;
    }
}

void p4_fm_voice_init(p4_fm_voice_t *v, float sample_rate)
{
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->sample_rate = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    p4_fm_patch_preset(&v->patch, 0);
}

void p4_fm_voice_set_patch(p4_fm_voice_t *v, const p4_fm_patch_t *patch)
{
    if (!v || !patch) return;
    v->patch = *patch;
    v->patch.algorithm %= P4_FM_NUM_ALGORITHMS;
    v->patch.feedback = clampf(v->patch.feedback, 0.0f, 1.0f);
    if (v->active) {
        update_op_increments(v);
    }
}

void p4_fm_voice_note_on(p4_fm_voice_t *v, uint8_t midi_note, float velocity)
{
    if (!v) return;
    v->note = midi_note;
    v->freq_hz = 440.0f * powf(2.0f, ((float)midi_note - 69.0f) * (1.0f / 12.0f));
    v->active = true;
    velocity = clampf(velocity, 0.01f, 1.0f);
    float key_norm = ((float)midi_note - 60.0f) * (1.0f / 60.0f);

    update_op_increments(v);
    for (int i = 0; i < P4_FM_NUM_OPS; i++) {
        p4_fm_op_state_t *st = &v->op[i];
        const p4_fm_op_param_t *op = &v->patch.op[i];
        st->phase = 0;
        st->out_prev = 0.0f;
        st->out_prev2 = 0.0f;
        st->env_val = 0.0f;
        float ks = 1.0f + op->key_scale * key_norm * 0.5f;
        ks = clampf(ks, 0.25f, 1.75f);
        st->vel_gain = ((1.0f - op->vel_sens) + op->vel_sens * velocity) * ks;
        start_env_segment(st, clampf(op->levels[0], 0.0f, 1.0f), op->rates[0], v->sample_rate, P4_FM_ENV_SEG0);
    }
}

void p4_fm_voice_note_off(p4_fm_voice_t *v)
{
    if (!v || !v->active) return;
    for (int i = 0; i < P4_FM_NUM_OPS; i++) {
        p4_fm_op_state_t *st = &v->op[i];
        const p4_fm_op_param_t *op = &v->patch.op[i];
        if (st->env_stage != P4_FM_ENV_OFF) {
            start_env_segment(st, 0.0f, op->rates[3], v->sample_rate, P4_FM_ENV_RELEASE);
        }
    }
}

static inline float step_op_env(p4_fm_op_state_t *st, const p4_fm_op_param_t *op, float sr)
{
    switch (st->env_stage) {
    case P4_FM_ENV_SEG0:
        st->env_val += st->env_inc;
        if ((st->env_inc >= 0.0f && st->env_val >= op->levels[0]) ||
            (st->env_inc <  0.0f && st->env_val <= op->levels[0])) {
            st->env_val = op->levels[0];
            start_env_segment(st, op->levels[1], op->rates[1], sr, P4_FM_ENV_SEG1);
        }
        break;
    case P4_FM_ENV_SEG1:
        st->env_val += st->env_inc;
        if ((st->env_inc >= 0.0f && st->env_val >= op->levels[1]) ||
            (st->env_inc <  0.0f && st->env_val <= op->levels[1])) {
            st->env_val = op->levels[1];
            start_env_segment(st, op->levels[2], op->rates[2], sr, P4_FM_ENV_SEG2);
        }
        break;
    case P4_FM_ENV_SEG2:
        st->env_val += st->env_inc;
        if ((st->env_inc >= 0.0f && st->env_val >= op->levels[2]) ||
            (st->env_inc <  0.0f && st->env_val <= op->levels[2])) {
            st->env_val = op->levels[2];
            st->env_stage = (op->levels[2] > 0.0005f) ? P4_FM_ENV_SUSTAIN : P4_FM_ENV_OFF;
        }
        break;
    case P4_FM_ENV_SUSTAIN:
        break;
    case P4_FM_ENV_RELEASE:
        st->env_val += st->env_inc;
        if (st->env_val <= 0.0001f) {
            st->env_val = 0.0f;
            st->env_stage = P4_FM_ENV_OFF;
        }
        break;
    case P4_FM_ENV_OFF:
    default:
        return 0.0f;
    }
    return st->env_val;
}

void p4_fm_voice_render_add(p4_fm_voice_t *v, float *out, uint32_t frames)
{
    if (!v || !v->active || !out) return;

    const fm_alg_desc_t *alg = &s_algs[v->patch.algorithm % P4_FM_NUM_ALGORITHMS];
    const uint8_t carriers = v->patch.use_custom_mat ? v->patch.custom_carriers : alg->carriers;
    const float fb_scale = v->patch.feedback * 1.4f;
    const float mod_scale = (1.0f + v->patch.mod_wheel * 0.5f) * 1.35f;

    /* Count carriers for constant output loudness normalization */
    int n_carr = 0;
    for (int i = 0; i < P4_FM_NUM_OPS; i++) {
        if (carriers & B(i)) n_carr++;
    }
    const float carr_norm = (n_carr > 0) ? (0.45f / sqrtf((float)n_carr)) : 0.45f;

    for (uint32_t n = 0; n < frames; n++) {
        float op_out[P4_FM_NUM_OPS];
        bool any_carrier_alive = false;

        /* Evaluate operators in descending order 5 -> 0 so modulators feed carriers in-sample */
        for (int i = P4_FM_NUM_OPS - 1; i >= 0; i--) {
            p4_fm_op_state_t *st = &v->op[i];
            const p4_fm_op_param_t *op = &v->patch.op[i];
            float env = step_op_env(st, op, v->sample_rate);
            if ((carriers & B(i)) && st->env_stage != P4_FM_ENV_OFF) {
                any_carrier_alive = true;
            }

            float pm = 0.0f;
            if (v->patch.use_custom_mat) {
                for (int src = 0; src < P4_FM_NUM_OPS; src++) {
                    float d = v->patch.custom_mod[i][src];
                    if (d != 0.0f) {
                        float s = (src > i) ? op_out[src] : v->op[src].out_prev;
                        pm += s * d;
                    }
                }
            } else {
                uint8_t mask = alg->mod_mask[i];
                for (int src = i + 1; src < P4_FM_NUM_OPS; src++) {
                    if (mask & B(src)) {
                        pm += op_out[src];
                    }
                }
                if (i == (int)alg->fb_op && fb_scale > 0.0f) {
                    /* 2-sample average prevents Nyquist self-oscillation on high feedback */
                    pm += 0.5f * (st->out_prev + st->out_prev2) * fb_scale;
                }
            }

            uint32_t ph_mod = st->phase + (uint32_t)((int32_t)(pm * mod_scale * 683565275.0f));
            float y = p4_fast_sin_ph32(ph_mod) * env * op->output_level * st->vel_gain;
            st->phase += st->phase_inc;
            st->out_prev2 = st->out_prev;
            st->out_prev = y;
            op_out[i] = y;
        }

        float sum = 0.0f;
        for (int i = 0; i < P4_FM_NUM_OPS; i++) {
            if (carriers & B(i)) sum += op_out[i];
        }
        out[n] += sum * carr_norm;

        if (!any_carrier_alive) {
            v->active = false;
            break;
        }
    }
}
