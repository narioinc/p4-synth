#include "p4synth/p4_mixer.h"
#include "p4synth/p4_fastmath.h"
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static void biquad_identity(p4_mix_biquad_t *q)
{
    q->b0 = 1.0f; q->b1 = 0.0f; q->b2 = 0.0f;
    q->a1 = 0.0f; q->a2 = 0.0f;
}

static void biquad_lowshelf(p4_mix_biquad_t *q, float sr, float fc, float gain_db)
{
    if (fabsf(gain_db) < 0.05f) { biquad_identity(q); return; }
    float A = powf(10.0f, gain_db * 0.025f);
    float w0 = 2.0f * (float)M_PI * fc / sr;
    float cs = cosf(w0), sn = sinf(w0);
    float alpha = sn * 0.5f * sqrtf(2.0f);
    float sqA2a = 2.0f * sqrtf(A) * alpha;

    float a0 = (A + 1.0f) + (A - 1.0f) * cs + sqA2a;
    q->b0 = (A * ((A + 1.0f) - (A - 1.0f) * cs + sqA2a)) / a0;
    q->b1 = (2.0f * A * ((A - 1.0f) - (A + 1.0f) * cs)) / a0;
    q->b2 = (A * ((A + 1.0f) - (A - 1.0f) * cs - sqA2a)) / a0;
    q->a1 = (-2.0f * ((A - 1.0f) + (A + 1.0f) * cs)) / a0;
    q->a2 = ((A + 1.0f) + (A - 1.0f) * cs - sqA2a) / a0;
}

static void biquad_peaking(p4_mix_biquad_t *q, float sr, float fc, float Q, float gain_db)
{
    if (fabsf(gain_db) < 0.05f) { biquad_identity(q); return; }
    float A = powf(10.0f, gain_db * 0.025f);
    float w0 = 2.0f * (float)M_PI * fc / sr;
    float cs = cosf(w0), sn = sinf(w0);
    float alpha = sn / (2.0f * Q);

    float a0 = 1.0f + alpha / A;
    q->b0 = (1.0f + alpha * A) / a0;
    q->b1 = (-2.0f * cs) / a0;
    q->b2 = (1.0f - alpha * A) / a0;
    q->a1 = (-2.0f * cs) / a0;
    q->a2 = (1.0f - alpha / A) / a0;
}

static void biquad_highshelf(p4_mix_biquad_t *q, float sr, float fc, float gain_db)
{
    if (fabsf(gain_db) < 0.05f) { biquad_identity(q); return; }
    float A = powf(10.0f, gain_db * 0.025f);
    float w0 = 2.0f * (float)M_PI * fc / sr;
    float cs = cosf(w0), sn = sinf(w0);
    float alpha = sn * 0.5f * sqrtf(2.0f);
    float sqA2a = 2.0f * sqrtf(A) * alpha;

    float a0 = (A + 1.0f) - (A - 1.0f) * cs + sqA2a;
    q->b0 = (A * ((A + 1.0f) + (A - 1.0f) * cs + sqA2a)) / a0;
    q->b1 = (-2.0f * A * ((A - 1.0f) + (A + 1.0f) * cs)) / a0;
    q->b2 = (A * ((A + 1.0f) + (A - 1.0f) * cs - sqA2a)) / a0;
    q->a1 = (2.0f * ((A - 1.0f) - (A + 1.0f) * cs)) / a0;
    q->a2 = ((A + 1.0f) - (A - 1.0f) * cs - sqA2a) / a0;
}

static inline void biquad_process_stereo(p4_mix_biquad_t *q, float *l, float *r)
{
    float xl = *l, xr = *r;
    float yl = q->b0 * xl + q->z1_l;
    q->z1_l = q->b1 * xl - q->a1 * yl + q->z2_l;
    q->z2_l = q->b2 * xl - q->a2 * yl;

    float yr = q->b0 * xr + q->z1_r;
    q->z1_r = q->b1 * xr - q->a1 * yr + q->z2_r;
    q->z2_r = q->b2 * xr - q->a2 * yr;

    *l = yl;
    *r = yr;
}

void p4_mixer_init(p4_mixer_t *m, float sample_rate, uint8_t num_channels)
{
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->sample_rate      = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    m->num_channels     = (num_channels < 1) ? 1 : ((num_channels > P4_MIXER_MAX_CHANNELS) ? P4_MIXER_MAX_CHANNELS : num_channels);
    m->sidechain_src_ch = -1;
    m->master_gain      = 1.0f;
    m->limiter_thresh   = 0.95f;
    m->limiter_gain     = 1.0f;

    p4_mix_ch_params_t def = {
        .gain = 1.0f,
        .pan = 0.0f,
        .eq_low_db = 0.0f,
        .eq_mid_db = 0.0f,
        .eq_high_db = 0.0f,
        .aux_send = { 0.0f, 0.0f },
        .sidechain_duck = 0.0f,
        .mute = false,
        .solo = false,
    };
    for (uint8_t i = 0; i < m->num_channels; i++) {
        p4_mixer_set_channel(m, i, &def);
    }
}

void p4_mixer_set_channel(p4_mixer_t *m, uint8_t ch_idx, const p4_mix_ch_params_t *params)
{
    if (!m || !params || ch_idx >= m->num_channels) return;
    p4_mix_channel_t *c = &m->ch[ch_idx];
    p4_mix_ch_params_t p = *params;
    p.gain           = clampf(p.gain, 0.0f, 2.0f);
    p.pan            = clampf(p.pan, -1.0f, 1.0f);
    p.eq_low_db      = clampf(p.eq_low_db, -12.0f, 12.0f);
    p.eq_mid_db      = clampf(p.eq_mid_db, -12.0f, 12.0f);
    p.eq_high_db     = clampf(p.eq_high_db, -12.0f, 12.0f);
    p.sidechain_duck = clampf(p.sidechain_duck, 0.0f, 1.0f);
    for (int a = 0; a < P4_MIXER_NUM_AUX; a++) {
        p.aux_send[a] = clampf(p.aux_send[a], 0.0f, 1.0f);
    }
    c->params = p;

    biquad_lowshelf(&c->eq_lo, m->sample_rate, 120.0f, p.eq_low_db);
    biquad_peaking(&c->eq_mid, m->sample_rate, 1000.0f, 0.9f, p.eq_mid_db);
    biquad_highshelf(&c->eq_hi, m->sample_rate, 6000.0f, p.eq_high_db);
}

void p4_mixer_set_sidechain_source(p4_mixer_t *m, int8_t src_ch)
{
    if (!m) return;
    if (src_ch >= (int8_t)m->num_channels) src_ch = -1;
    m->sidechain_src_ch = src_ch;
}

void p4_mixer_process(p4_mixer_t *m,
                      const float * const *in_l, const float * const *in_r,
                      float * const *aux_l, float * const *aux_r,
                      float *out_l, float *out_r,
                      uint32_t frames)
{
    if (!m || !out_l || !out_r || frames == 0) return;

    memset(out_l, 0, frames * sizeof(float));
    memset(out_r, 0, frames * sizeof(float));
    if (aux_l && aux_r) {
        for (int a = 0; a < P4_MIXER_NUM_AUX; a++) {
            if (aux_l[a]) memset(aux_l[a], 0, frames * sizeof(float));
            if (aux_r[a]) memset(aux_r[a], 0, frames * sizeof(float));
        }
    }

    bool any_solo = false;
    for (uint8_t i = 0; i < m->num_channels; i++) {
        if (m->ch[i].params.solo) { any_solo = true; break; }
    }

    /* Update sidechain detector envelope from trigger channel (fast 2ms attack, 140ms release) */
    const float sc_att = 1.0f - expf(-1.0f / (0.002f * m->sample_rate));
    const float sc_rel = 1.0f - expf(-1.0f / (0.140f * m->sample_rate));
    if (m->sidechain_src_ch >= 0 && in_l && in_l[m->sidechain_src_ch]) {
        const float *sl = in_l[m->sidechain_src_ch];
        const float *sr = (in_r && in_r[m->sidechain_src_ch]) ? in_r[m->sidechain_src_ch] : sl;
        for (uint32_t n = 0; n < frames; n++) {
            float det = fmaxf(fabsf(sl[n]), fabsf(sr[n]));
            float c = (det > m->sc_env) ? sc_att : sc_rel;
            m->sc_env += c * (det - m->sc_env);
        }
    } else {
        m->sc_env *= 0.9f;
    }

    for (uint8_t i = 0; i < m->num_channels; i++) {
        p4_mix_channel_t *c = &m->ch[i];
        const float *cl = (in_l) ? in_l[i] : NULL;
        const float *cr = (in_r && in_r[i]) ? in_r[i] : cl;
        if (!cl) {
            c->rms_l *= 0.85f; c->rms_r *= 0.85f; c->peak *= 0.85f;
            continue;
        }

        bool audible = !c->params.mute && (!any_solo || c->params.solo);
        float duck_g = 1.0f;
        if (m->sidechain_src_ch >= 0 && (int8_t)i != m->sidechain_src_ch && c->params.sidechain_duck > 0.001f) {
            duck_g = 1.0f - clampf(m->sc_env * 2.2f, 0.0f, 1.0f) * c->params.sidechain_duck;
            if (duck_g < 0.05f) duck_g = 0.05f;
        }

        float pan01 = 0.5f * (c->params.pan + 1.0f);
        float g_l = (audible ? c->params.gain * duck_g : 0.0f) * p4_fast_sin_turns(0.25f * (1.0f - pan01)) * 1.41421356f;
        float g_r = (audible ? c->params.gain * duck_g : 0.0f) * p4_fast_sin_turns(0.25f * pan01) * 1.41421356f;

        float sq_l = 0.0f, sq_r = 0.0f, pk = 0.0f;
        for (uint32_t n = 0; n < frames; n++) {
            float l = cl[n];
            float r = cr[n];
            biquad_process_stereo(&c->eq_lo, &l, &r);
            biquad_process_stereo(&c->eq_mid, &l, &r);
            biquad_process_stereo(&c->eq_hi, &l, &r);

            l *= g_l;
            r *= g_r;
            out_l[n] += l;
            out_r[n] += r;

            if (aux_l && aux_r && audible) {
                for (int a = 0; a < P4_MIXER_NUM_AUX; a++) {
                    float s = c->params.aux_send[a];
                    if (s > 0.001f && aux_l[a] && aux_r[a]) {
                        aux_l[a][n] += l * s;
                        aux_r[a][n] += r * s;
                    }
                }
            }

            sq_l += l * l;
            sq_r += r * r;
            float ap = fmaxf(fabsf(l), fabsf(r));
            if (ap > pk) pk = ap;
        }
        float inv_n = 1.0f / (float)frames;
        c->rms_l = 0.7f * c->rms_l + 0.3f * sqrtf(sq_l * inv_n);
        c->rms_r = 0.7f * c->rms_r + 0.3f * sqrtf(sq_r * inv_n);
        c->peak  = (pk > c->peak) ? pk : (c->peak * 0.92f);
    }

    /* Master bus gain + brickwall peak limiter + soft ceiling */
    const float lim_rel = 1.0f - expf(-1.0f / (0.080f * m->sample_rate));
    const float thresh = clampf(m->limiter_thresh, 0.2f, 0.99f);
    float m_sq_l = 0.0f, m_sq_r = 0.0f, m_pk_l = 0.0f, m_pk_r = 0.0f;

    for (uint32_t n = 0; n < frames; n++) {
        float l = out_l[n] * m->master_gain;
        float r = out_r[n] * m->master_gain;
        float pk = fmaxf(fabsf(l), fabsf(r));

        float target_g = (pk > thresh) ? (thresh / pk) : 1.0f;
        if (target_g < m->limiter_gain) {
            m->limiter_gain = target_g; /* Instantaneous attack prevents overs */
        } else {
            m->limiter_gain += lim_rel * (target_g - m->limiter_gain);
        }

        l = p4_fast_tanhf(l * m->limiter_gain);
        r = p4_fast_tanhf(r * m->limiter_gain);
        out_l[n] = l;
        out_r[n] = r;

        m_sq_l += l * l;
        m_sq_r += r * r;
        if (fabsf(l) > m_pk_l) m_pk_l = fabsf(l);
        if (fabsf(r) > m_pk_r) m_pk_r = fabsf(r);
    }

    float inv_n = 1.0f / (float)frames;
    m->master_rms_l  = 0.7f * m->master_rms_l + 0.3f * sqrtf(m_sq_l * inv_n);
    m->master_rms_r  = 0.7f * m->master_rms_r + 0.3f * sqrtf(m_sq_r * inv_n);
    m->master_peak_l = (m_pk_l > m->master_peak_l) ? m_pk_l : (m->master_peak_l * 0.92f);
    m->master_peak_r = (m_pk_r > m->master_peak_r) ? m_pk_r : (m->master_peak_r * 0.92f);
}

float p4_mixer_get_limiter_gr_db(const p4_mixer_t *m)
{
    if (!m || m->limiter_gain >= 0.9999f) return 0.0f;
    return 20.0f * p4_fast_log10f(fmaxf(m->limiter_gain, 1e-4f));
}
