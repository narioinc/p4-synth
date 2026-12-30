#include "p4synth/p4_fx.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline float IRAM_ATTR flush_denorm(float x)
{
    return (fabsf(x) < 1e-20f || !isfinite(x)) ? 0.0f : x;
}

static inline float IRAM_ATTR fx_fast_tanhf(float x)
{
    if (!isfinite(x)) return 0.0f;
    if (x > 3.0f)  return 1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* ============================================================================
 * 1. ZDF 4-Pole Moog Ladder Filter
 * ============================================================================ */
void p4_moog_init(p4_moog_ladder_t *f, float sample_rate)
{
    memset(f, 0, sizeof(*f));
    f->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    p4_moog_set(f, 2000.0f, 0.2f, 1.2f);
}

void p4_moog_set(p4_moog_ladder_t *f, float cutoff_hz, float reso, float drive)
{
    if (cutoff_hz < 40.0f) cutoff_hz = 40.0f;
    if (cutoff_hz > f->sr * 0.36f) cutoff_hz = f->sr * 0.36f;
    if (reso < 0.0f) reso = 0.0f;
    if (reso > 0.80f) reso = 0.80f;
    if (drive < 0.5f) drive = 0.5f;
    if (drive > 2.5f) drive = 2.5f;
    f->cutoff_hz = cutoff_hz;
    f->reso = reso;
    f->drive = drive;
    float g = p4_fast_tan_pi(cutoff_hz / f->sr);
    f->g_coef = g / (1.0f + g);
}

float IRAM_ATTR p4_moog_process(p4_moog_ladder_t *f, float x)
{
    float G = f->g_coef;
    float G2 = G * G;
    float G3 = G2 * G;
    float G4 = G2 * G2;
    /* Musical analog ladder ceiling (k <= 3.2) with passband compensation & IRAM Padé saturation */
    float k = 3.2f * f->reso;
    float comp = 1.0f + 0.35f * k;

    float S = G3 * f->s[0] + G2 * f->s[1] + G * f->s[2] + f->s[3];
    float u = (fx_fast_tanhf(x * f->drive * comp) - k * fx_fast_tanhf(S)) / (1.0f + k * G4);
    u = fx_fast_tanhf(u);

    for (int i = 0; i < 4; i++) {
        float v = (u - f->s[i]) * G;
        float y = v + f->s[i];
        f->s[i] = flush_denorm(y + v);
        u = y;
    }
    return u;
}

/* ============================================================================
 * 2. Cytomic TPT SVF
 * ============================================================================ */
void p4_svf_init(p4_cytomic_svf_t *f, float sample_rate)
{
    memset(f, 0, sizeof(*f));
    f->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    p4_svf_set(f, 2000.0f, 0.707f);
}

void p4_svf_set(p4_cytomic_svf_t *f, float cutoff_hz, float q)
{
    if (cutoff_hz < 20.0f) cutoff_hz = 20.0f;
    if (cutoff_hz > f->sr * 0.44f) cutoff_hz = f->sr * 0.44f;
    if (q < 0.5f) q = 0.5f;
    if (q > 20.0f) q = 20.0f;
    f->g = p4_fast_tan_pi(cutoff_hz / f->sr);
    f->k = 1.0f / q;
    f->a1 = 1.0f / (1.0f + f->g * (f->g + f->k));
    f->a2 = f->g * f->a1;
    f->a3 = f->g * f->a2;
}

float IRAM_ATTR p4_svf_process(p4_cytomic_svf_t *f, float x, p4_svf_mode_t mode)
{
    float v3 = x - f->ic2eq;
    float v1 = f->a1 * f->ic1eq + f->a2 * v3;
    float v2 = f->ic2eq + f->a2 * f->ic1eq + f->a3 * v3;
    f->ic1eq = flush_denorm(2.0f * v1 - f->ic1eq);
    f->ic2eq = flush_denorm(2.0f * v2 - f->ic2eq);

    switch (mode) {
        case P4_SVF_BP:    return v1;
        case P4_SVF_HP:    return x - f->k * v1 - v2;
        case P4_SVF_NOTCH: return x - f->k * v1;
        case P4_SVF_LP:
        default:           return v2;
    }
}

/* ============================================================================
 * 3. 4-Tap Stereo BBD Chorus
 * ============================================================================ */
void p4_chorus_init(p4_chorus_t *c, float sample_rate)
{
    memset(c, 0, sizeof(*c));
    c->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    c->rate_hz = 0.6f;
    c->depth_ms = 3.5f;
    c->mix = 0.35f;
}

void p4_chorus_set(p4_chorus_t *c, float rate_hz, float depth_ms, float mix)
{
    c->rate_hz = fmaxf(0.05f, fminf(rate_hz, 8.0f));
    c->depth_ms = fmaxf(0.2f, fminf(depth_ms, 12.0f));
    c->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

static inline IRAM_ATTR float read_delay_lin(const float *buf, uint32_t mask, uint32_t wr, float delay_samps)
{
    float rpos = (float)wr - delay_samps;
    if (rpos < 0.0f) rpos += (float)(mask + 1u);
    uint32_t i0 = (uint32_t)rpos;
    float frac = rpos - (float)i0;
    i0 &= mask;
    uint32_t i1 = (i0 + 1u) & mask;
    return buf[i0] + frac * (buf[i1] - buf[i0]);
}

void IRAM_ATTR p4_chorus_process_block(p4_chorus_t *c, float *left, float *right, size_t n)
{
    const uint32_t mask = P4_CHORUS_BUF_LEN - 1u;
    const float inc = (2.0f * (float)M_PI * c->rate_hz) / c->sr;
    const float base = 0.010f * c->sr; /* 10 ms center delay */
    const float depth = (c->depth_ms * 0.001f) * c->sr;
    const float wet = c->mix;
    const float dry = 1.0f - wet * 0.5f;

    for (size_t i = 0; i < n; i++) {
        c->buf_l[c->wr] = left[i];
        c->buf_r[c->wr] = right[i];

        float s1 = p4_fast_sin_rad(c->phase);
        float s2 = p4_fast_cos_rad(c->phase);
        float l1 = read_delay_lin(c->buf_l, mask, c->wr, base + depth * s1);
        float l2 = read_delay_lin(c->buf_l, mask, c->wr, base - depth * s2);
        float r1 = read_delay_lin(c->buf_r, mask, c->wr, base - depth * s1);
        float r2 = read_delay_lin(c->buf_r, mask, c->wr, base + depth * s2);

        left[i]  = left[i]  * dry + 0.5f * (l1 + l2) * wet;
        right[i] = right[i] * dry + 0.5f * (r1 + r2) * wet;

        c->wr = (c->wr + 1u) & mask;
        c->phase += inc;
        if (c->phase >= 2.0f * (float)M_PI) c->phase -= 2.0f * (float)M_PI;
    }
}

/* ============================================================================
 * 4. Stereo Tape Delay (PSRAM-backed)
 * ============================================================================ */
bool p4_tape_delay_init(p4_tape_delay_t *d, float sample_rate, uint32_t max_ms)
{
    memset(d, 0, sizeof(*d));
    d->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    if (max_ms < 100) max_ms = 100;
    if (max_ms > 4000) max_ms = 4000;
    d->max_frames = (uint32_t)((d->sr * (float)max_ms) / 1000.0f) + 64u;
    d->buf_l = (float *)heap_caps_calloc(d->max_frames, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    d->buf_r = (float *)heap_caps_calloc(d->max_frames, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    d->delay_ms = 375.0f;
    d->feedback = 0.45f;
    d->mix = 0.30f;
    d->flutter = 0.25f;
    return (d->buf_l != NULL && d->buf_r != NULL);
}

void p4_tape_delay_set(p4_tape_delay_t *d, float delay_ms, float feedback, float mix, float flutter)
{
    float max_ms = ((float)(d->max_frames - 32u) * 1000.0f) / d->sr;
    d->delay_ms = fmaxf(10.0f, fminf(delay_ms, max_ms));
    d->feedback = fmaxf(0.0f, fminf(feedback, 0.92f));
    d->mix = fmaxf(0.0f, fminf(mix, 1.0f));
    d->flutter = fmaxf(0.0f, fminf(flutter, 1.0f));
}

void IRAM_ATTR p4_tape_delay_process_block(p4_tape_delay_t *d, float *left, float *right, size_t n)
{
    if (!d->buf_l || !d->buf_r) return;
    const float wow_inc = (2.0f * (float)M_PI * 1.8f) / d->sr;
    const float base_samps = (d->delay_ms * 0.001f) * d->sr;
    const uint32_t max_f = d->max_frames;
    const float max_ff = (float)max_f;

    for (size_t i = 0; i < n; i++) {
        float mod = p4_fast_sin_rad(d->wow_phase) * d->flutter * 18.0f;
        float rp_l = (float)d->wr - (base_samps + mod);
        float rp_r = (float)d->wr - (base_samps * 0.75f - mod); /* Ping-pong offset */
        if (rp_l < 0.0f) rp_l += max_ff;
        if (rp_r < 0.0f) rp_r += max_ff;
        uint32_t il0 = (uint32_t)rp_l;
        if (il0 >= max_f) il0 -= max_f;
        uint32_t il1 = (il0 + 1u >= max_f) ? 0u : (il0 + 1u);
        float fl = rp_l - (float)(uint32_t)rp_l;
        uint32_t ir0 = (uint32_t)rp_r;
        if (ir0 >= max_f) ir0 -= max_f;
        uint32_t ir1 = (ir0 + 1u >= max_f) ? 0u : (ir0 + 1u);
        float fr = rp_r - (float)(uint32_t)rp_r;

        /* Linear-interpolated delay read eliminates wow/flutter stepping crackles */
        float dl = d->buf_l[il0] + fl * (d->buf_l[il1] - d->buf_l[il0]);
        float dr = d->buf_r[ir0] + fr * (d->buf_r[ir1] - d->buf_r[ir0]);
        /* Warm tape lowpass in feedback path */
        d->tone_lp_l = flush_denorm(d->tone_lp_l + 0.35f * (dl - d->tone_lp_l));
        d->tone_lp_r = flush_denorm(d->tone_lp_r + 0.35f * (dr - d->tone_lp_r));

        d->buf_l[d->wr] = fx_fast_tanhf(left[i]  + d->tone_lp_r * d->feedback);
        d->buf_r[d->wr] = fx_fast_tanhf(right[i] + d->tone_lp_l * d->feedback);

        left[i]  = left[i]  * (1.0f - d->mix * 0.5f) + dl * d->mix;
        right[i] = right[i] * (1.0f - d->mix * 0.5f) + dr * d->mix;

        if (++d->wr >= d->max_frames) d->wr = 0;
        d->wow_phase += wow_inc;
        if (d->wow_phase >= 2.0f * (float)M_PI) d->wow_phase -= 2.0f * (float)M_PI;
    }
}

/* ============================================================================
 * 5. 4x4 Hadamard FDN Reverb (PSRAM-backed)
 * ============================================================================ */
bool p4_fdn_reverb_init(p4_fdn_reverb_t *r, float sample_rate)
{
    static const uint32_t primes[P4_FDN_LINES] = { 1601, 2111, 2657, 3313 };
    memset(r, 0, sizeof(*r));
    r->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    r->decay = 0.78f;
    r->damping = 0.35f;
    r->mix = 0.30f;

    for (int i = 0; i < P4_FDN_LINES; i++) {
        r->len[i] = primes[i];
        /* 38.7 KB total: prefer Internal SRAM so Core 1 reverb never stalls on PSRAM display bursts */
        r->line[i] = (float *)heap_caps_calloc(primes[i], sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!r->line[i]) {
            r->line[i] = (float *)heap_caps_calloc(primes[i], sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (!r->line[i]) return false;
    }
    return true;
}

void p4_fdn_reverb_set(p4_fdn_reverb_t *r, float decay, float damping, float mix)
{
    r->decay = fmaxf(0.05f, fminf(decay, 0.96f));
    r->damping = fmaxf(0.0f, fminf(damping, 0.92f));
    r->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_fdn_reverb_process_block(p4_fdn_reverb_t *r, float *left, float *right, size_t n)
{
    if (!r->line[0]) return;
    const float g = r->decay * 0.5f; /* 0.5 normalizes 4x4 Hadamard unitary matrix */
    const float lp_a = 1.0f - r->damping;

    for (size_t i = 0; i < n; i++) {
        float x0 = r->line[0][r->idx[0]];
        float x1 = r->line[1][r->idx[1]];
        float x2 = r->line[2][r->idx[2]];
        float x3 = r->line[3][r->idx[3]];

        /* Fast 4x4 Hadamard orthogonal mixing matrix */
        float h0 = (x0 + x1 + x2 + x3) * g;
        float h1 = (x0 - x1 + x2 - x3) * g;
        float h2 = (x0 + x1 - x2 - x3) * g;
        float h3 = (x0 - x1 - x2 + x3) * g;
        float h[4] = { h0, h1, h2, h3 };
        float in_l = left[i] * 0.5f;
        float in_r = right[i] * 0.5f;

        for (int k = 0; k < 4; k++) {
            r->damp_lp[k] = flush_denorm(r->damp_lp[k] + lp_a * (h[k] - r->damp_lp[k]));
            r->line[k][r->idx[k]] = fx_fast_tanhf(r->damp_lp[k] + ((k & 1) ? in_r : in_l));
            if (++r->idx[k] >= r->len[k]) r->idx[k] = 0;
        }

        float wet_l = (x0 + x2) * 0.5f;
        float wet_r = (x1 + x3) * 0.5f;
        left[i]  = left[i]  * (1.0f - r->mix * 0.4f) + wet_l * r->mix;
        right[i] = right[i] * (1.0f - r->mix * 0.4f) + wet_r * r->mix;
    }
}

/* ============================================================================
 * 6. Master Bus Compressor / Limiter
 * ============================================================================ */
void p4_comp_init(p4_compressor_t *c, float sample_rate)
{
    memset(c, 0, sizeof(*c));
    c->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    p4_comp_set(c, 0.65f, 3.5f, 4.0f, 90.0f, 1.0f);
}

void p4_comp_set(p4_compressor_t *c, float threshold, float ratio,
                 float attack_ms, float release_ms, float makeup)
{
    c->threshold = fmaxf(0.05f, fminf(threshold, 1.0f));
    c->ratio = fmaxf(1.0f, fminf(ratio, 20.0f));
    c->makeup = fmaxf(0.5f, fminf(makeup, 4.0f));
    c->atk_coef = expf(-1.0f / (0.001f * fmaxf(0.5f, attack_ms) * c->sr));
    c->rel_coef = expf(-1.0f / (0.001f * fmaxf(5.0f, release_ms) * c->sr));
}

void IRAM_ATTR p4_comp_process_block(p4_compressor_t *c, float *left, float *right, size_t n)
{
    const float slope = 1.0f - (1.0f / c->ratio);
    for (size_t i = 0; i < n; i++) {
        float det = fmaxf(fabsf(left[i]), fabsf(right[i]));
        float coef = (det > c->env) ? c->atk_coef : c->rel_coef;
        c->env = flush_denorm(det + coef * (c->env - det));

        float gain = c->makeup;
        if (c->env > c->threshold) {
            /* Fast branchless gain reduction — avoids Flash-resident powf() per sample */
            float over = c->env / c->threshold;
            gain /= (1.0f + (over - 1.0f) * slope);
        }
        left[i]  = fx_fast_tanhf(left[i]  * gain);
        right[i] = fx_fast_tanhf(right[i] * gain);
    }
}

/* ============================================================================
 * 7. Buchla-Style West-Coast Wavefolder
 * ============================================================================ */
void p4_wavefolder_init(p4_wavefolder_t *wf)
{
    if (!wf) return;
    wf->drive = 2.0f;
    wf->symmetry = 0.0f;
    wf->mix = 0.0f;
}

void p4_wavefolder_set(p4_wavefolder_t *wf, float drive, float symmetry, float mix)
{
    if (!wf) return;
    wf->drive = fmaxf(1.0f, fminf(drive, 8.0f));
    wf->symmetry = fmaxf(-0.5f, fminf(symmetry, 0.5f));
    wf->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_wavefolder_process_block(p4_wavefolder_t *wf, float *left, float *right, size_t n)
{
    if (!wf || wf->mix <= 0.001f) return;
    const float dry = 1.0f - wf->mix;
    const float wet = wf->mix;
    const float sym = wf->symmetry;
    const float drv = wf->drive;
    for (size_t i = 0; i < n; i++) {
        float wl = p4_fast_sin_rad((left[i]  + sym) * drv) * 0.85f;
        float wr = p4_fast_sin_rad((right[i] + sym) * drv) * 0.85f;
        left[i]  = left[i]  * dry + wl * wet;
        right[i] = right[i] * dry + wr * wet;
    }
}

/* ============================================================================
 * 8. Lo-Fi Bitcrusher & Sample-Rate Decimator
 * ============================================================================ */
void p4_bitcrusher_init(p4_bitcrusher_t *bc)
{
    if (!bc) return;
    memset(bc, 0, sizeof(*bc));
    bc->bits = 12.0f;
    bc->downsample = 1;
    bc->mix = 0.0f;
}

void p4_bitcrusher_set(p4_bitcrusher_t *bc, float bits, uint16_t downsample, float mix)
{
    if (!bc) return;
    bc->bits = fmaxf(2.0f, fminf(bits, 16.0f));
    bc->downsample = (downsample < 1) ? 1 : (downsample > 32 ? 32 : downsample);
    bc->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_bitcrusher_process_block(p4_bitcrusher_t *bc, float *left, float *right, size_t n)
{
    if (!bc || bc->mix <= 0.001f) return;
    const float levels = p4_fast_exp2f(bc->bits - 1.0f);
    const float inv_lvl = 1.0f / levels;
    const float dry = 1.0f - bc->mix;
    const float wet = bc->mix;
    const uint16_t ds = bc->downsample ? bc->downsample : 1;
    /* Warm DAC reconstruction filter removes razor-sharp Dirac pops while preserving crunch */
    float lp_coef = 2.2f / ((float)ds + 2.0f);
    if (lp_coef > 0.65f) lp_coef = 0.65f;
    if (lp_coef < 0.14f) lp_coef = 0.14f;
    if (bc->hold_cnt >= ds) bc->hold_cnt = 0;

    for (size_t i = 0; i < n; i++) {
        if (bc->hold_cnt == 0) {
            /* Mid-tread truncation (single-cycle RV32F fcvt.w.s rtz) eliminates +-1 LSB tail chatter */
            float sl = left[i]  * levels;
            float sr = right[i] * levels;
            if (sl >  65536.0f) sl =  65536.0f; else if (sl < -65536.0f) sl = -65536.0f;
            if (sr >  65536.0f) sr =  65536.0f; else if (sr < -65536.0f) sr = -65536.0f;
            bc->hold_l = (float)(int32_t)sl * inv_lvl;
            bc->hold_r = (float)(int32_t)sr * inv_lvl;
        }
        if (++bc->hold_cnt >= ds) bc->hold_cnt = 0;
        bc->lp_l = flush_denorm(bc->lp_l + lp_coef * (bc->hold_l - bc->lp_l));
        bc->lp_r = flush_denorm(bc->lp_r + lp_coef * (bc->hold_r - bc->lp_r));
        left[i]  = left[i]  * dry + bc->lp_l * wet;
        right[i] = right[i] * dry + bc->lp_r * wet;
    }
}

/* ============================================================================
 * 9. 6-Stage Stereo All-Pass Phaser
 * ============================================================================ */
void p4_phaser_init(p4_phaser_t *ph, float sample_rate)
{
    if (!ph) return;
    memset(ph, 0, sizeof(*ph));
    ph->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    ph->rate_hz = 0.45f;
    ph->depth = 0.7f;
    ph->feedback = 0.45f;
    ph->mix = 0.0f;
}

void p4_phaser_set(p4_phaser_t *ph, float rate_hz, float depth, float feedback, float mix)
{
    if (!ph) return;
    ph->rate_hz = fmaxf(0.05f, fminf(rate_hz, 6.0f));
    ph->depth = fmaxf(0.0f, fminf(depth, 1.0f));
    ph->feedback = fmaxf(-0.80f, fminf(feedback, 0.80f));
    ph->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_phaser_process_block(p4_phaser_t *ph, float *left, float *right, size_t n)
{
    if (!ph || ph->mix <= 0.001f) return;
    const float inc = (2.0f * (float)M_PI * ph->rate_hz) / ph->sr;
    const float inv_sr = 1.0f / ph->sr;
    const float wet = ph->mix;
    float al = 0.0f, ar = 0.0f;
    for (size_t i = 0; i < n; i++) {
        if ((i & 3u) == 0) {
            /* 12 kHz control-rate LFO update (>= 2000x oversampled for <= 6 Hz phaser LFO) */
            float lfo_l = 0.5f + 0.5f * p4_fast_sin_rad(ph->phase);
            float lfo_r = 0.5f + 0.5f * p4_fast_cos_rad(ph->phase);
            float fl = 280.0f + ph->depth * 2600.0f * lfo_l;
            float fr = 280.0f + ph->depth * 2600.0f * lfo_r;
            float gl = p4_fast_tan_pi(fl * inv_sr);
            float gr = p4_fast_tan_pi(fr * inv_sr);
            al = (gl - 1.0f) / (gl + 1.0f);
            ar = (gr - 1.0f) / (gr + 1.0f);
        }

        float xl = left[i]  + ph->fb_l * ph->feedback;
        float xr = right[i] + ph->fb_r * ph->feedback;
        for (int s = 0; s < P4_PHASER_STAGES; s++) {
            float yl = -al * xl + ph->z_l[s];
            ph->z_l[s] = flush_denorm(xl + al * yl);
            xl = yl;
            float yr = -ar * xr + ph->z_r[s];
            ph->z_r[s] = flush_denorm(xr + ar * yr);
            xr = yr;
        }
        ph->fb_l = fx_fast_tanhf(xl);
        ph->fb_r = fx_fast_tanhf(xr);
        left[i]  = left[i]  * (1.0f - wet * 0.5f) + xl * wet * 0.5f;
        right[i] = right[i] * (1.0f - wet * 0.5f) + xr * wet * 0.5f;

        ph->phase += inc;
        if (ph->phase >= 2.0f * (float)M_PI) ph->phase -= 2.0f * (float)M_PI;
    }
}

/* ============================================================================
 * 10. Stereo Through-Zero Flanger
 * ============================================================================ */
void p4_flanger_init(p4_flanger_t *fl, float sample_rate)
{
    if (!fl) return;
    memset(fl, 0, sizeof(*fl));
    fl->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    fl->rate_hz = 0.30f;
    fl->depth_ms = 2.5f;
    fl->feedback = 0.45f;
    fl->mix = 0.0f;
}

void p4_flanger_set(p4_flanger_t *fl, float rate_hz, float depth_ms, float feedback, float mix)
{
    if (!fl) return;
    fl->rate_hz = fmaxf(0.05f, fminf(rate_hz, 5.0f));
    fl->depth_ms = fmaxf(0.2f, fminf(depth_ms, 6.0f));
    fl->feedback = fmaxf(-0.78f, fminf(feedback, 0.78f));
    fl->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_flanger_process_block(p4_flanger_t *fl, float *left, float *right, size_t n)
{
    if (!fl || fl->mix <= 0.001f) return;
    const uint32_t mask = P4_FLANGER_BUF_LEN - 1u;
    const float inc = (2.0f * (float)M_PI * fl->rate_hz) / fl->sr;
    const float depth = (fl->depth_ms * 0.001f) * fl->sr;
    const float wet = fl->mix;
    for (size_t i = 0; i < n; i++) {
        float dl = 4.0f + (0.5f + 0.5f * p4_fast_sin_rad(fl->phase)) * depth;
        float dr = 4.0f + (0.5f + 0.5f * p4_fast_cos_rad(fl->phase)) * depth;
        float wl = read_delay_lin(fl->buf_l, mask, fl->wr, dl);
        float wr = read_delay_lin(fl->buf_r, mask, fl->wr, dr);
        fl->buf_l[fl->wr] = fx_fast_tanhf(left[i]  + wl * fl->feedback);
        fl->buf_r[fl->wr] = fx_fast_tanhf(right[i] + wr * fl->feedback);
        left[i]  = left[i]  * (1.0f - wet * 0.5f) + wl * wet * 0.5f;
        right[i] = right[i] * (1.0f - wet * 0.5f) + wr * wet * 0.5f;
        fl->wr = (fl->wr + 1u) & mask;
        fl->phase += inc;
        if (fl->phase >= 2.0f * (float)M_PI) fl->phase -= 2.0f * (float)M_PI;
    }
}
