#include "p4synth/p4_physical.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include "esp_attr.h"

static inline float IRAM_ATTR clampf(float x, float lo, float hi)
{
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

static inline float IRAM_ATTR phys_noise(uint32_t *rng)
{
    *rng = (*rng) * 1664525u + 1013904223u;
    return (float)(int32_t)(*rng) * (1.0f / 2147483648.0f);
}

static inline float IRAM_ATTR dl_read_lin(const float *buf, uint32_t wr, float delay_samps)
{
    if (delay_samps < 2.0f) delay_samps = 2.0f;
    if (delay_samps > (float)(P4_PHYS_DELAY_LEN - 3U)) delay_samps = (float)(P4_PHYS_DELAY_LEN - 3U);
    float rpos = (float)wr - delay_samps;
    if (rpos < 0.0f) rpos += (float)P4_PHYS_DELAY_LEN;
    uint32_t ri = (uint32_t)rpos;
    float frac = rpos - (float)ri;
    uint32_t i0 = ri & P4_PHYS_DELAY_MSK;
    uint32_t i1 = (i0 + 1U) & P4_PHYS_DELAY_MSK;
    return buf[i0] + frac * (buf[i1] - buf[i0]);
}

void p4_physical_init(p4_physical_voice_t *v, float sample_rate, p4_phys_model_t model)
{
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->sample_rate = (sample_rate > 1000.0f) ? sample_rate : 48000.0f;
    v->rng         = 0x2468ACE1u;
    v->freq_hz     = 220.0f;

    v->params.model         = model;
    v->params.pressure      = 0.65f;
    v->params.position      = (model == P4_PHYS_BOWED_STRING) ? 0.18f : 0.45f;
    v->params.damping       = (model == P4_PHYS_FLUTE) ? 0.30f : 0.22f;
    v->params.brightness    = 0.65f;
    v->params.breath_noise  = (model == P4_PHYS_FLUTE) ? 0.14f : 0.05f;
    v->params.vibrato_hz    = 5.2f;
    v->params.vibrato_depth = 0.12f;
}

void p4_physical_set_params(p4_physical_voice_t *v, const p4_physical_params_t *params)
{
    if (!v || !params) return;
    v->params.model         = params->model;
    v->params.pressure      = clampf(params->pressure, 0.0f, 1.0f);
    v->params.position      = clampf(params->position, 0.05f, 0.95f);
    v->params.damping       = clampf(params->damping, 0.0f, 0.95f);
    v->params.brightness    = clampf(params->brightness, 0.0f, 1.0f);
    v->params.breath_noise  = clampf(params->breath_noise, 0.0f, 1.0f);
    v->params.vibrato_hz    = clampf(params->vibrato_hz, 0.0f, 12.0f);
    v->params.vibrato_depth = clampf(params->vibrato_depth, 0.0f, 1.0f);
}

void p4_physical_note_on(p4_physical_voice_t *v, float freq_hz, float velocity)
{
    if (!v) return;
    v->freq_hz = clampf(freq_hz, 48.0f, 2400.0f);
    v->vel     = clampf(velocity, 0.05f, 1.0f);
    v->gate    = true;
    v->active  = true;
    /* Small excitation impulse breaks symmetry for instant bow/jet/lip startup */
    v->dl_a[v->wr_a & P4_PHYS_DELAY_MSK] += 0.02f * v->vel;
}

void p4_physical_note_off(p4_physical_voice_t *v)
{
    if (!v) return;
    v->gate = false;
}

void p4_physical_set_freq(p4_physical_voice_t *v, float freq_hz)
{
    if (!v) return;
    v->freq_hz = clampf(freq_hz, 48.0f, 2400.0f);
}

void IRAM_ATTR p4_physical_render_add(p4_physical_voice_t *v, float *out, size_t frames)
{
    if (!v || !out || frames == 0 || !v->active) return;

    const float inv_sr    = 1.0f / v->sample_rate;
    const float vib_inc   = v->params.vibrato_hz * inv_sr;
    const float lp_alpha  = 0.12f + (1.0f - v->params.damping) * 0.78f;
    const float atk_coef  = (v->params.model == P4_PHYS_BOWED_STRING) ? 0.0012f : 0.0045f;
    const float rel_coef  = 0.00045f;
    const float bright    = 0.35f + v->params.brightness * 0.65f;

    float max_abs = 0.0f;

    for (size_t i = 0; i < frames; i++) {
        /* Smooth excitation envelope */
        float tgt_env = v->gate ? v->vel : 0.0f;
        v->env += (v->gate ? atk_coef : rel_coef) * (tgt_env - v->env);

        /* Vibrato modulation */
        v->vib_phase += vib_inc;
        if (v->vib_phase >= 1.0f) v->vib_phase -= 1.0f;
        float vib_semi = p4_fast_sin_turns(v->vib_phase) * v->params.vibrato_depth * v->env;
        float f_now = v->freq_hz * p4_fast_exp2f(vib_semi * (1.0f / 12.0f));
        float total_delay = v->sample_rate / f_now;
        float nz = phys_noise(&v->rng) * v->params.breath_noise * v->env;

        float samp = 0.0f;

        if (v->params.model == P4_PHYS_BOWED_STRING) {
            /* Dual waveguide string split at bow position (nut + bridge segments) */
            float beta = clampf(v->params.position, 0.08f, 0.45f);
            float d_bridge = total_delay * beta;
            float d_nut    = total_delay * (1.0f - beta);

            float nut_vel    = dl_read_lin(v->dl_a, v->wr_a, d_nut);
            float bridge_vel = dl_read_lin(v->dl_b, v->wr_b, d_bridge);

            /* Bridge reflection lowpass filter */
            v->lp_state = p4_fast_scrub(v->lp_state + lp_alpha * (-0.985f * bridge_vel - v->lp_state));
            float refl_bridge = v->lp_state;
            float refl_nut    = -0.992f * nut_vel;

            /* Classic Julius O. Smith Helmholtz stick-slip bow-table reflection function */
            float bow_vel = (0.18f + v->params.pressure * 0.45f) * v->env + nz * 0.12f;
            float dv = bow_vel - (refl_nut + refl_bridge);
            float slope = 4.2f - v->params.pressure * 2.2f;
            float ad = fabsf(dv * slope + 0.75f);
            float bow_refl = clampf(1.0f / (ad * ad * ad * ad), 0.01f, 0.98f);
            float new_vel = dv * bow_refl;

            v->dl_a[v->wr_a & P4_PHYS_DELAY_MSK] = p4_fast_tanhf(refl_bridge + new_vel);
            v->dl_b[v->wr_b & P4_PHYS_DELAY_MSK] = p4_fast_tanhf(refl_nut + new_vel);
            v->wr_a++;
            v->wr_b++;
            samp = refl_bridge * bright * 0.85f;

        } else if (v->params.model == P4_PHYS_FLUTE) {
            /* Jet-driven air column waveguide (bore = dl_a, jet = dl_b) */
            float bore_d = total_delay - 2.0f;
            float jet_d  = bore_d * clampf(v->params.position * 0.65f, 0.15f, 0.55f);

            float bore_out = dl_read_lin(v->dl_a, v->wr_a, bore_d);
            v->lp_state = p4_fast_scrub(v->lp_state + lp_alpha * (bore_out - v->lp_state));
            float bore_refl = -0.94f * v->lp_state;

            float breath = (0.55f + v->params.pressure * 0.45f) * v->env + nz * 0.35f;
            float jet_in = breath - 0.52f * bore_refl;
            v->dl_b[v->wr_b & P4_PHYS_DELAY_MSK] = jet_in;
            float jet_out = dl_read_lin(v->dl_b, v->wr_b, jet_d);
            v->wr_b++;

            /* Classic cubic air-jet nonlinearity: x - x^3 clamped to [-1, 1] */
            float jx = clampf(jet_out * 1.4f, -1.15f, 1.15f);
            float jet_nl = clampf(jx - jx * jx * jx, -1.0f, 1.0f);

            float bore_in = p4_fast_tanhf(jet_nl * 0.58f + bore_refl * 0.94f);
            v->dl_a[v->wr_a & P4_PHYS_DELAY_MSK] = bore_in;
            v->wr_a++;
            samp = bore_in * bright * 0.82f;

        } else {
            /* P4_PHYS_BRASS: 2nd-order resonant lip reed + flared bore waveguide */
            float bore_d = total_delay - 1.5f;
            float bore_out = dl_read_lin(v->dl_a, v->wr_a, bore_d);
            v->lp_state = p4_fast_scrub(v->lp_state + lp_alpha * (bore_out - v->lp_state));

            /* Lip resonant frequency tracks fundamental + lip tension (position) */
            float lip_hz = clampf(f_now * (0.90f + v->params.position * 0.45f), 50.0f, 3500.0f);
            float w = 2.0f * 3.14159265f * lip_hz * inv_sr;
            float r = 0.994f - v->params.damping * 0.03f;
            float a1 = -2.0f * r * p4_fast_cos_rad(w);
            float a2 = r * r;
            float lip_gain = (1.0f + a1 + a2) * 3.2f;

            float breath = (0.55f + v->params.pressure * 0.65f) * v->env + nz * 0.14f;
            float delta_p = breath - 0.85f * v->lp_state;
            float lip_y = p4_fast_scrub(lip_gain * delta_p - a1 * v->lip_y1 - a2 * v->lip_y2);
            v->lip_y2 = v->lip_y1;
            v->lip_y1 = clampf(lip_y, -1.5f, 1.5f);

            /* One-way lip valve aperture + open-bell inverted bore reflection */
            float valve = clampf(0.18f + 0.82f * v->lip_y1, 0.0f, 1.0f);
            float bore_refl = -0.94f * v->lp_state;
            float bore_in = p4_fast_tanhf(valve * delta_p * 0.78f + (1.0f - valve * 0.45f) * bore_refl);
            v->dl_a[v->wr_a & P4_PHYS_DELAY_MSK] = bore_in;
            v->wr_a++;
            samp = (bore_in + 0.45f * v->lp_state) * bright * 0.90f;
        }

        /* 1st-order DC blocker (~15 Hz) */
        float dc_y = samp - v->dc_x1 + 0.998f * v->dc_y1;
        v->dc_x1 = samp;
        v->dc_y1 = p4_fast_scrub(dc_y);

        float ax = fabsf(dc_y);
        if (ax > max_abs) max_abs = ax;
        out[i] += dc_y;
    }

    if (!v->gate && v->env < 0.0005f && max_abs < 0.0002f) {
        v->active = false;
    }
}
