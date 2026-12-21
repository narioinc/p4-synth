#include "p4synth/p4_physmod.h"

#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline float ks_rand(uint32_t *rng)
{
    *rng = (*rng) * 1664525u + 1013904223u;
    return ((float)(*rng >> 8) * (2.0f / 16777216.0f)) - 1.0f;
}

void p4_ks_init(p4_karplus_t *ks, float sample_rate)
{
    memset(ks, 0, sizeof(*ks));
    ks->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    ks->len = 128;
    ks->damping = 0.994f;
    ks->brightness = 0.65f;
    ks->rng = 0xCAFEBABEu;
}

void p4_ks_pluck(p4_karplus_t *ks, float freq_hz, float velocity, float brightness, float damping)
{
    if (!ks) return;
    if (freq_hz < 50.0f) freq_hz = 50.0f;
    if (freq_hz > ks->sr * 0.25f) freq_hz = ks->sr * 0.25f;
    uint32_t L = (uint32_t)(ks->sr / freq_hz);
    if (L < 8) L = 8;
    if (L >= P4_KS_MAX_LEN) L = P4_KS_MAX_LEN - 1u;

    ks->len = L;
    ks->idx = 0;
    ks->lp_prev = 0.0f;
    ks->brightness = fmaxf(0.1f, fminf(brightness, 0.95f));
    ks->damping = 0.960f + fmaxf(0.0f, fminf(damping, 1.0f)) * 0.0392f;

    /* Fill delay line with filtered noise burst (pick position / mallet excitation) */
    float lp = 0.0f;
    for (uint32_t i = 0; i < L; i++) {
        float n = ks_rand(&ks->rng) * velocity;
        lp += ks->brightness * (n - lp);
        ks->buf[i] = lp;
    }
}

float p4_ks_process(p4_karplus_t *ks)
{
    if (!ks || ks->len == 0) return 0.0f;
    float cur = ks->buf[ks->idx];
    float avg = ks->brightness * cur + (1.0f - ks->brightness) * ks->lp_prev;
    ks->lp_prev = cur;
    float next = avg * ks->damping;
    if (fabsf(next) < 1e-20f || !isfinite(next)) next = 0.0f;
    ks->buf[ks->idx] = next;
    if (++ks->idx >= ks->len) ks->idx = 0;
    return cur;
}

/* ============================================================================
 * 16-Mode Parallel Modal Resonator Bank (2-pole damped cosine oscillators)
 * ============================================================================ */
void p4_modal_init(p4_modal_bank_t *m, float sample_rate)
{
    memset(m, 0, sizeof(*m));
    m->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    p4_modal_tune(m, 220.0f, 0.25f, 0.65f, 0.70f);
}

void p4_modal_tune(p4_modal_bank_t *m, float base_freq_hz,
                   float structure, float brightness, float damping)
{
    if (!m) return;
    /* Inharmonicity factor sweeps from harmonic strings (0) -> marimba (0.3) -> metallic bell (1.0) */
    static const float bell_ratios[P4_MODAL_MODES] = {
        1.00f, 2.00f, 2.76f, 3.00f, 4.07f, 5.40f, 6.13f, 7.21f,
        8.34f, 9.52f, 10.7f, 11.9f, 13.1f, 14.4f, 15.8f, 17.2f
    };
    float st = fmaxf(0.0f, fminf(structure, 1.0f));
    float br = fmaxf(0.05f, fminf(brightness, 1.0f));
    float dp = fmaxf(0.05f, fminf(damping, 1.0f));

    for (int i = 0; i < P4_MODAL_MODES; i++) {
        float harm = (float)(i + 1);
        float ratio = harm * (1.0f - st) + bell_ratios[i] * st;
        float f = base_freq_hz * ratio;
        if (f > m->sr * 0.44f) {
            m->gain[i] = 0.0f;
            m->a1[i] = 0.0f;
            m->a2[i] = 0.0f;
            continue;
        }
        float w = 2.0f * (float)M_PI * f / m->sr;
        float r = 0.992f + dp * 0.0076f - (float)i * 0.00025f * (1.1f - br);
        if (r > 0.9996f) r = 0.9996f;
        if (r < 0.9500f) r = 0.9500f;
        m->a1[i] = 2.0f * r * cosf(w);
        m->a2[i] = -(r * r);
        m->gain[i] = (0.28f / sqrtf(harm)) * powf(br, (float)i * 0.15f);
    }
}

float p4_modal_process(p4_modal_bank_t *m, float exciter)
{
    if (!m) return 0.0f;
    float sum = 0.0f;
    for (int i = 0; i < P4_MODAL_MODES; i++) {
        if (m->gain[i] <= 0.0f) continue;
        float y = m->a1[i] * m->y1[i] + m->a2[i] * m->y2[i] + exciter * m->gain[i];
        if (fabsf(y) < 1e-20f || !isfinite(y)) y = 0.0f;
        m->y2[i] = m->y1[i];
        m->y1[i] = y;
        sum += y;
    }
    return sum;
}
