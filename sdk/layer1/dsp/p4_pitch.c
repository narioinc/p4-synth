#include "p4synth/p4_pitch.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include "esp_attr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void p4_pitch_init(p4_pitch_shifter_t *p, float sample_rate)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    p->semitones = 12.0f; /* Classic +1 octave shimmer default */
    p->mix = 0.0f;
    p->shimmer_fb = 0.35f;
}

void p4_pitch_set(p4_pitch_shifter_t *p, float semitones, float mix, float shimmer_fb)
{
    if (!p) return;
    p->semitones  = fmaxf(-12.0f, fminf(semitones, 12.0f));
    p->mix        = fmaxf(0.0f, fminf(mix, 1.0f));
    p->shimmer_fb = fmaxf(0.0f, fminf(shimmer_fb, 0.78f));
}

static inline float IRAM_ATTR read_lin(const float *buf, uint32_t wr, float delay_samps)
{
    const uint32_t mask = P4_PITCH_BUF_LEN - 1u;
    float rpos = (float)wr - delay_samps;
    if (rpos < 0.0f) rpos += (float)P4_PITCH_BUF_LEN;
    uint32_t ri = (uint32_t)rpos;
    float frac = rpos - (float)ri;
    uint32_t i0 = ri & mask;
    uint32_t i1 = (i0 + 1u) & mask;
    return buf[i0] + frac * (buf[i1] - buf[i0]);
}

void IRAM_ATTR p4_pitch_process_block(p4_pitch_shifter_t *p, float *left, float *right, size_t n)
{
    if (!p || p->mix <= 0.001f) return;

    const uint32_t mask = P4_PITCH_BUF_LEN - 1u;
    const float win_samps = 2048.0f; /* ~42.6 ms grain window */
    const float ratio = p4_fast_exp2f(p->semitones * (1.0f / 12.0f));
    const float phase_inc = (1.0f - ratio) * (1.0f / 2048.0f);
    const float wet = p->mix;
    const float dry = 1.0f - wet * 0.45f;
    const float fb = p->shimmer_fb;

    for (size_t i = 0; i < n; i++) {
        float ph1 = p->phase;
        float ph2 = ph1 + 0.5f;
        if (ph2 >= 1.0f) ph2 -= 1.0f;

        /* Complementary Hann windows: cos(2*pi*(ph1 + 0.5)) == -cos(2*pi*ph1) -> w2 == 1.0f - w1 */
        float w1 = 0.5f * (1.0f - p4_fast_cos_turns(ph1));
        float w2 = 1.0f - w1;

        float d1 = 32.0f + ph1 * win_samps;
        float d2 = 32.0f + ph2 * win_samps;

        float wl = read_lin(p->buf_l, p->wr, d1) * w1 + read_lin(p->buf_l, p->wr, d2) * w2;
        float wr = read_lin(p->buf_r, p->wr, d1) * w1 + read_lin(p->buf_r, p->wr, d2) * w2;

        /* Warm lowpass on shimmer feedback to avoid metallic high-frequency buildup */
        p->lp_l = p4_fast_scrub(p->lp_l + 0.35f * (wl - p->lp_l));
        p->lp_r = p4_fast_scrub(p->lp_r + 0.35f * (wr - p->lp_r));

        p->buf_l[p->wr] = p4_fast_tanhf(left[i]  + p->lp_r * fb);
        p->buf_r[p->wr] = p4_fast_tanhf(right[i] + p->lp_l * fb);
        p->wr = (p->wr + 1u) & mask;

        left[i]  = left[i]  * dry + wl * wet;
        right[i] = right[i] * dry + wr * wet;

        p->phase += phase_inc;
        if (p->phase >= 1.0f) p->phase -= 1.0f;
        if (p->phase < 0.0f)  p->phase += 1.0f;
    }
}
