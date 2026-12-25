#include "p4synth/p4_additive.h"
#include "p4synth/p4_fastmath.h"
#include <string.h>
#include <math.h>

typedef struct {
    float f[3];   /* Formant center frequencies (Hz) */
    float bw[3];  /* Formant bandwidths (Hz) */
    float g[3];   /* Relative linear gains */
} vowel_formant_t;

static const vowel_formant_t s_vowels[6] = {
    /* NONE */ { { 1000.0f, 2000.0f, 3000.0f }, { 500.0f, 500.0f, 500.0f }, { 1.0f, 1.0f, 1.0f } },
    /* /a/  */ { {  730.0f, 1090.0f, 2440.0f }, {  90.0f, 110.0f, 170.0f }, { 1.0f, 0.70f, 0.35f } },
    /* /e/  */ { {  530.0f, 1840.0f, 2480.0f }, {  80.0f, 120.0f, 170.0f }, { 1.0f, 0.65f, 0.40f } },
    /* /i/  */ { {  270.0f, 2290.0f, 3010.0f }, {  60.0f, 100.0f, 150.0f }, { 1.0f, 0.55f, 0.35f } },
    /* /o/  */ { {  570.0f,  840.0f, 2410.0f }, {  85.0f, 100.0f, 160.0f }, { 1.0f, 0.65f, 0.25f } },
    /* /u/  */ { {  300.0f,  870.0f, 2240.0f }, {  65.0f,  95.0f, 150.0f }, { 1.0f, 0.50f, 0.20f } },
};

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static float formant_gain_at(const p4_additive_params_t *p, float freq_hz)
{
    if (p->vowel == P4_VOWEL_NONE || p->formant_mix <= 0.001f) return 1.0f;
    const vowel_formant_t *vf = &s_vowels[(int)p->vowel % 6];
    float resp = 0.08f;
    for (int k = 0; k < 3; k++) {
        float fc = vf->f[k] * p->formant_shift;
        float d = (freq_hz - fc) / vf->bw[k];
        resp += vf->g[k] * expf(-0.5f * d * d);
    }
    return (1.0f - p->formant_mix) + p->formant_mix * resp;
}

static void recompute_partials(p4_additive_t *a)
{
    const p4_additive_params_t *p = &a->params;
    const float nyquist = a->sample_rate * 0.46f;
    const double scale = 4294967296.0 / (double)a->sample_rate;
    const float tilt_exp = 1.0f - p->tilt * 0.85f; /* -1 -> 1.85 (dark), 0 -> 1.0 (saw), +1 -> 0.15 (bright) */

    float energy = 0.0f;
    for (int i = 0; i < P4_ADDITIVE_MAX_PARTIALS; i++) {
        if (i >= (int)p->num_partials) {
            a->amp[i] = 0.0f;
            a->inc[i] = 0;
            continue;
        }
        float n = (float)(i + 1);
        float fn = n * a->freq_hz * sqrtf(1.0f + p->inharmonicity * n * n);
        if (fn >= nyquist || fn <= 0.0f) {
            a->amp[i] = 0.0f;
            a->inc[i] = 0;
            continue;
        }

        a->inc[i] = (uint32_t)(fn * scale);

        float w;
        if (a->use_custom_amps) {
            w = a->custom_amp[i];
        } else {
            w = powf(n, -tilt_exp);
            bool is_even = ((i + 1) & 1) == 0;
            if (p->odd_even < 0.0f && is_even) {
                w *= (1.0f + p->odd_even); /* -1 kills even partials -> square-like */
            } else if (p->odd_even > 0.0f && !is_even && i > 0) {
                w *= (1.0f - p->odd_even); /* +1 suppresses upper odd partials */
            }
            if (p->comb_depth > 0.001f) {
                float c = 0.5f * (1.0f + p4_fast_sin_turns((float)i * p->comb_freq * 0.125f));
                w *= (1.0f - p->comb_depth) + p->comb_depth * c;
            }
        }

        w *= formant_gain_at(p, fn);
        /* Smooth rolloff in the top 8% before Nyquist */
        if (fn > nyquist * 0.92f) {
            float t = (nyquist - fn) / (nyquist * 0.08f);
            w *= clampf(t, 0.0f, 1.0f);
        }

        a->amp[i] = w;
        energy += w * w;
    }

    float norm = (energy > 1e-6f) ? (0.55f / sqrtf(energy)) : 0.0f;
    for (int i = 0; i < (int)p->num_partials; i++) {
        a->amp[i] *= norm;
    }
}

void p4_additive_init(p4_additive_t *a, float sample_rate)
{
    if (!a) return;
    memset(a, 0, sizeof(*a));
    a->sample_rate = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    a->freq_hz = 220.0f;
    a->params.num_partials = 24;
    a->params.tilt = 0.0f;
    a->params.odd_even = 0.0f;
    a->params.inharmonicity = 0.0f;
    a->params.comb_depth = 0.0f;
    a->params.comb_freq = 2.0f;
    a->params.formant_mix = 0.0f;
    a->params.formant_shift = 1.0f;
    a->params.vowel = P4_VOWEL_NONE;
    recompute_partials(a);
}

void p4_additive_set_params(p4_additive_t *a, const p4_additive_params_t *params)
{
    if (!a || !params) return;
    p4_additive_params_t p = *params;
    if (p.num_partials < 1) p.num_partials = 1;
    if (p.num_partials > P4_ADDITIVE_MAX_PARTIALS) p.num_partials = P4_ADDITIVE_MAX_PARTIALS;
    p.tilt          = clampf(p.tilt, -1.0f, 1.0f);
    p.odd_even      = clampf(p.odd_even, -1.0f, 1.0f);
    p.inharmonicity = clampf(p.inharmonicity, 0.0f, 0.08f);
    p.comb_depth    = clampf(p.comb_depth, 0.0f, 1.0f);
    p.comb_freq     = clampf(p.comb_freq, 0.5f, 8.0f);
    p.formant_mix   = clampf(p.formant_mix, 0.0f, 1.0f);
    p.formant_shift = clampf(p.formant_shift, 0.5f, 2.0f);
    a->params = p;
    recompute_partials(a);
}

void p4_additive_set_freq(p4_additive_t *a, float freq_hz)
{
    if (!a) return;
    a->freq_hz = clampf(freq_hz, 16.0f, a->sample_rate * 0.45f);
    recompute_partials(a);
}

void p4_additive_set_custom_partials(p4_additive_t *a, const float *weights, uint8_t count)
{
    if (!a) return;
    if (!weights || count == 0) {
        a->use_custom_amps = false;
    } else {
        a->use_custom_amps = true;
        memset(a->custom_amp, 0, sizeof(a->custom_amp));
        uint8_t n = (count < P4_ADDITIVE_MAX_PARTIALS) ? count : P4_ADDITIVE_MAX_PARTIALS;
        for (uint8_t i = 0; i < n; i++) {
            a->custom_amp[i] = clampf(weights[i], 0.0f, 1.0f);
        }
    }
    recompute_partials(a);
}

void p4_additive_reset_phase(p4_additive_t *a)
{
    if (!a) return;
    memset(a->phase, 0, sizeof(a->phase));
}

void p4_additive_render(p4_additive_t *a, float *out, uint32_t frames)
{
    if (!a || !out) return;
    const int n_part = (int)a->params.num_partials;
    for (uint32_t n = 0; n < frames; n++) {
        float acc = 0.0f;
        for (int i = 0; i < n_part; i++) {
            float g = a->amp[i];
            if (g <= 1e-5f) continue;
            acc += p4_fast_sin_ph32(a->phase[i]) * g;
            a->phase[i] += a->inc[i];
        }
        out[n] = acc;
    }
}
