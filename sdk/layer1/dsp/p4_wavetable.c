#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_fastmath.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_dsp.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define WT_N        P4_WT_FRAME_LEN        /* 2048 */
#define WT_HALF_N   (P4_WT_FRAME_LEN / 2)  /* 1024 */
#define WT_STRIDE   P4_WT_FRAME_STRIDE     /* 2064 (64-byte aligned, +1 guard sample) */

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline uint16_t bank_stride(const p4_wavetable_bank_t *bank)
{
    return (bank && bank->frame_stride >= WT_N) ? bank->frame_stride : WT_N;
}

const float *p4_wt_bank_frame_ptr(const p4_wavetable_bank_t *bank, uint8_t mip, uint16_t frame_idx)
{
    if (!bank || bank->num_frames == 0) return NULL;
    if (frame_idx >= bank->num_frames) frame_idx = (uint16_t)(bank->num_frames - 1u);
    uint16_t stride = bank_stride(bank);
    const float *base = NULL;
    if (bank->mip_slots[0] && bank->mip_slots[1]) {
        base = bank->mip_slots[bank->frame_slot[frame_idx] & 1u];
    } else {
        base = bank->mipmaps ? bank->mipmaps : bank->frames;
    }
    if (!base) return NULL;
    if (mip >= bank->num_mips) mip = (uint8_t)(bank->num_mips > 0 ? bank->num_mips - 1u : 0u);
    return &base[((size_t)mip * (size_t)bank->num_frames + (size_t)frame_idx) * (size_t)stride];
}

/* ============================================================================
 * 1. Packed N/2 (1024-pt Complex) Real-FFT / Real-IFFT Engine (Core 0)
 * ============================================================================ */

static bool  s_wt_fft_ready = false;
static float s_tw_cos[WT_HALF_N / 2 + 1];
static float s_tw_sin[WT_HALF_N / 2 + 1];

/* Scratch buffers in static BSS/PSRAM for Core 0 baking (never touched by Core 1) */
static float s_fft_z[WT_N];            /* 1024 complex floats = 2048 floats (8 KB) */
static float s_spec_re[WT_HALF_N + 1]; /* 1025 positive real bins (4.1 KB) */
static float s_spec_im[WT_HALF_N + 1]; /* 1025 positive imag bins (4.1 KB) */
static float s_tmp_wave[WT_N];         /* 2048 floats (8 KB) */

static void wt_fft_ensure_init(void)
{
    if (s_wt_fft_ready) return;
    dsps_fft2r_init_fc32(NULL, WT_HALF_N);
    for (int k = 0; k <= WT_HALF_N / 2; k++) {
        double ang = (2.0 * M_PI * (double)k) / (double)WT_N;
        s_tw_cos[k] = (float)cos(ang);
        s_tw_sin[k] = (float)sin(ang);
    }
    s_wt_fft_ready = true;
}

/* Forward 2048-pt Real FFT -> positive spectrum (re[0..1024], im[0..1024]) */
static void wt_rfft_2048(const float *x_in, float *re_out, float *im_out)
{
    wt_fft_ensure_init();
    /* Pack even/odd real samples into 1024 complex pairs */
    memcpy(s_fft_z, x_in, WT_N * sizeof(float));
    dsps_fft2r_fc32(s_fft_z, WT_HALF_N);
    dsps_bit_rev_fc32(s_fft_z, WT_HALF_N);

    float z0r = s_fft_z[0];
    float z0i = s_fft_z[1];
    re_out[0]         = z0r + z0i;
    im_out[0]         = 0.0f;
    re_out[WT_HALF_N] = z0r - z0i;
    im_out[WT_HALF_N] = 0.0f;

    const int q = WT_HALF_N / 2; /* 512 */
    for (int k = 1; k <= q; k++) {
        int nk = WT_HALF_N - k;
        float z1r = s_fft_z[2 * k],      z1i = s_fft_z[2 * k + 1];
        float z2r = s_fft_z[2 * nk],     z2i = -s_fft_z[2 * nk + 1]; /* conj(Z[N/2-k]) */

        float er = 0.5f * (z1r + z2r);
        float ei = 0.5f * (z1i + z2i);
        /* O_k = -i/2 * (Z1 - Z2) = 0.5*(z1i - z2i) - i*0.5*(z1r - z2r) */
        float or_ = 0.5f * (z1i - z2i);
        float oi  = -0.5f * (z1r - z2r);

        /* W_k = cos - i*sin */
        float wc = s_tw_cos[k];
        float ws = s_tw_sin[k];
        float wr = wc * or_ + ws * oi;
        float wi = wc * oi  - ws * or_;

        re_out[k]  = er + wr;
        im_out[k]  = ei + wi;
        if (k != nk) {
            re_out[nk] = er - wr;
            im_out[nk] = -(ei - wi);
        }
    }
}

/* Inverse 2048-pt Real IFFT from positive spectrum (re[0..1024], im[0..1024]) -> x_out[2048] */
static void wt_irfft_2048(const float *re_in, const float *im_in, float *x_out)
{
    wt_fft_ensure_init();
    /* Repack into conjugate of Z[0..1023] so forward FFT gives conj(z) * 1024 */
    s_fft_z[0] = 0.5f * (re_in[0] + re_in[WT_HALF_N]);
    s_fft_z[1] = -0.5f * (re_in[0] - re_in[WT_HALF_N]); /* conjugated */

    const int q = WT_HALF_N / 2; /* 512 */
    for (int k = 1; k <= q; k++) {
        int nk = WT_HALF_N - k;
        float ar = re_in[k],   ai = im_in[k];
        float br = re_in[nk],  bi = -im_in[nk]; /* conj(X[N/2-k]) */

        float er = 0.5f * (ar + br);
        float ei = 0.5f * (ai + bi);
        float dr = 0.5f * (ar - br);
        float di = 0.5f * (ai - bi);

        /* W_k* = cos + i*sin; O_k = W_k* * D_k */
        float wc = s_tw_cos[k];
        float ws = s_tw_sin[k];
        float or_ = wc * dr - ws * di;
        float oi  = wc * di + ws * dr;

        /* Z[k] = E + i*O = (er - oi) + i*(ei + or_) -> store conj */
        s_fft_z[2 * k]     = er - oi;
        s_fft_z[2 * k + 1] = -(ei + or_);
        if (k != nk) {
            /* Z[nk] = conj(E - i*O) = (er + oi) - i*(ei - or_) -> store conj */
            s_fft_z[2 * nk]     = er + oi;
            s_fft_z[2 * nk + 1] = ei - or_;
        }
    }

    dsps_fft2r_fc32(s_fft_z, WT_HALF_N);
    dsps_bit_rev_fc32(s_fft_z, WT_HALF_N);

    const float inv_half = 1.0f / (float)WT_HALF_N;
    for (int n = 0; n < WT_HALF_N; n++) {
        x_out[2 * n]     =  s_fft_z[2 * n]     * inv_half;
        x_out[2 * n + 1] = -s_fft_z[2 * n + 1] * inv_half;
    }
}

/* ============================================================================
 * 2. Parametric Wave Sections & 12 Built-In Presets (Core 0)
 * ============================================================================ */

void p4_wt_sections_preset(p4_wt_section_list_t *list, p4_wt_section_preset_t preset)
{
    if (!list) return;
    memset(list, 0, sizeof(*list));

    switch (preset) {
        case P4_WT_PRESET_SINE:
            list->num_sections = 2;
            list->sections[0] = (p4_wt_section_t){ 0.50f,  0.0f,  0.0f,  1.0f, 1, P4_WT_SEC_SINE_LOBE };
            list->sections[1] = (p4_wt_section_t){ 1.00f,  0.0f,  0.0f, -1.0f, 1, P4_WT_SEC_SINE_LOBE };
            break;

        case P4_WT_PRESET_WARM_SAW:
            list->num_sections = 3;
            list->sections[0] = (p4_wt_section_t){ 0.04f,  0.0f,  0.95f,  0.0f, 1, P4_WT_SEC_COSINE };
            list->sections[1] = (p4_wt_section_t){ 0.96f,  0.95f, -0.95f, -0.18f, 1, P4_WT_SEC_TENSION };
            list->sections[2] = (p4_wt_section_t){ 1.00f, -0.95f,  0.0f,  0.0f, 1, P4_WT_SEC_COSINE };
            break;

        case P4_WT_PRESET_ASYM_PULSE:
            list->num_sections = 4;
            list->sections[0] = (p4_wt_section_t){ 0.04f,  0.0f,  0.92f, 0.2f, 1, P4_WT_SEC_SMOOTHSTEP };
            list->sections[1] = (p4_wt_section_t){ 0.36f,  0.92f, 0.85f, 0.0f, 1, P4_WT_SEC_TENSION };
            list->sections[2] = (p4_wt_section_t){ 0.42f,  0.85f, -0.88f, 0.3f, 1, P4_WT_SEC_SMOOTHSTEP };
            list->sections[3] = (p4_wt_section_t){ 1.00f, -0.88f,  0.0f, -0.2f, 1, P4_WT_SEC_TENSION };
            break;

        case P4_WT_PRESET_SUB_TRI:
            list->num_sections = 3;
            list->sections[0] = (p4_wt_section_t){ 0.25f,  0.0f,  0.95f, 0.0f, 1, P4_WT_SEC_TENSION };
            list->sections[1] = (p4_wt_section_t){ 0.75f,  0.95f, -0.95f, 0.0f, 1, P4_WT_SEC_TENSION };
            list->sections[2] = (p4_wt_section_t){ 1.00f, -0.95f,  0.0f, 0.0f, 1, P4_WT_SEC_TENSION };
            break;

        case P4_WT_PRESET_SHARKFIN:
            list->num_sections = 3;
            list->sections[0] = (p4_wt_section_t){ 0.42f,  0.0f,  0.96f,  0.65f, 1, P4_WT_SEC_TENSION };
            list->sections[1] = (p4_wt_section_t){ 0.56f,  0.96f, -0.92f, -0.55f, 1, P4_WT_SEC_SMOOTHSTEP };
            list->sections[2] = (p4_wt_section_t){ 1.00f, -0.92f,  0.0f,  0.50f, 1, P4_WT_SEC_TENSION };
            break;

        case P4_WT_PRESET_FORMANT_PINCH:
            list->num_sections = 3;
            list->sections[0] = (p4_wt_section_t){ 0.48f,  0.0f,  0.2f,  0.95f, 3, P4_WT_SEC_SINE_LOBE };
            list->sections[1] = (p4_wt_section_t){ 0.78f,  0.2f, -0.7f, -0.85f, 2, P4_WT_SEC_SINE_LOBE };
            list->sections[2] = (p4_wt_section_t){ 1.00f, -0.7f,  0.0f,  0.40f, 1, P4_WT_SEC_COSINE };
            break;

        case P4_WT_PRESET_REESE_NOTCH:
            list->num_sections = 4;
            list->sections[0] = (p4_wt_section_t){ 0.25f,  0.0f,  0.95f,  0.45f, 1, P4_WT_SEC_TENSION };
            list->sections[1] = (p4_wt_section_t){ 0.50f,  0.95f, -0.25f, -0.65f, 1, P4_WT_SEC_SMOOTHSTEP };
            list->sections[2] = (p4_wt_section_t){ 0.75f, -0.25f, -0.95f,  0.55f, 1, P4_WT_SEC_TENSION };
            list->sections[3] = (p4_wt_section_t){ 1.00f, -0.95f,  0.0f,  0.35f, 1, P4_WT_SEC_COSINE };
            break;

        case P4_WT_PRESET_FM_PLUCK:
            list->num_sections = 3;
            list->sections[0] = (p4_wt_section_t){ 0.35f,  0.0f,  0.5f,  0.95f, 4, P4_WT_SEC_SINE_LOBE };
            list->sections[1] = (p4_wt_section_t){ 0.70f,  0.5f, -0.8f, -0.75f, 2, P4_WT_SEC_SINE_LOBE };
            list->sections[2] = (p4_wt_section_t){ 1.00f, -0.8f,  0.0f,  0.20f, 1, P4_WT_SEC_SMOOTHSTEP };
            break;

        case P4_WT_PRESET_FOLDED_ROAR:
            list->num_sections = 5;
            list->sections[0] = (p4_wt_section_t){ 0.20f,  0.0f,  0.95f,  0.2f, 1, P4_WT_SEC_COSINE };
            list->sections[1] = (p4_wt_section_t){ 0.40f,  0.95f, -0.65f, 0.0f, 1, P4_WT_SEC_COSINE };
            list->sections[2] = (p4_wt_section_t){ 0.60f, -0.65f,  0.80f, 0.0f, 1, P4_WT_SEC_COSINE };
            list->sections[3] = (p4_wt_section_t){ 0.80f,  0.80f, -0.95f, 0.0f, 1, P4_WT_SEC_COSINE };
            list->sections[4] = (p4_wt_section_t){ 1.00f, -0.95f,  0.0f, -0.2f, 1, P4_WT_SEC_COSINE };
            break;

        case P4_WT_PRESET_NES_PULSE25:
            list->num_sections = 2;
            list->sections[0] = (p4_wt_section_t){ 0.50f,  0.90f, -0.90f, -0.50f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[1] = (p4_wt_section_t){ 1.00f, -0.90f, -0.90f,  0.00f, 1, P4_WT_SEC_TENSION };
            break;

        case P4_WT_PRESET_STAIRS_4BIT:
            list->num_sections = 6;
            list->sections[0] = (p4_wt_section_t){ 0.16f,  0.90f,  0.90f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[1] = (p4_wt_section_t){ 0.33f,  0.45f,  0.45f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[2] = (p4_wt_section_t){ 0.50f,  0.10f,  0.10f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[3] = (p4_wt_section_t){ 0.67f, -0.25f, -0.25f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[4] = (p4_wt_section_t){ 0.84f, -0.65f, -0.65f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            list->sections[5] = (p4_wt_section_t){ 1.00f, -0.90f, -0.90f, 0.0f, 1, P4_WT_SEC_PULSE_STEP };
            break;

        case P4_WT_PRESET_VOCAL_VOWEL:
        default:
            list->num_sections = 4;
            list->sections[0] = (p4_wt_section_t){ 0.30f,  0.0f,  0.85f,  0.95f, 5, P4_WT_SEC_SINE_LOBE };
            list->sections[1] = (p4_wt_section_t){ 0.55f,  0.85f, -0.35f, -0.70f, 3, P4_WT_SEC_SINE_LOBE };
            list->sections[2] = (p4_wt_section_t){ 0.80f, -0.35f, -0.75f,  0.40f, 2, P4_WT_SEC_SINE_LOBE };
            list->sections[3] = (p4_wt_section_t){ 1.00f, -0.75f,  0.0f,  0.20f, 1, P4_WT_SEC_SMOOTHSTEP };
            break;
    }
}

void p4_wt_eval_sections(const p4_wt_section_list_t *list, float *out_2048)
{
    if (!out_2048) return;
    if (!list || list->num_sections == 0) {
        for (int i = 0; i < WT_N; i++) {
            out_2048[i] = sinf((2.0f * (float)M_PI * (float)i) / (float)WT_N);
        }
        return;
    }

    int m = list->num_sections;
    if (m > P4_WT_MAX_SECTIONS) m = P4_WT_MAX_SECTIONS;

    /* Precompute Fritsch-Carlson monotone cubic tangents across section endpoints */
    float xs[P4_WT_MAX_SECTIONS + 1];
    float ys[P4_WT_MAX_SECTIONS + 1];
    float dk[P4_WT_MAX_SECTIONS];
    float mk[P4_WT_MAX_SECTIONS + 1];

    xs[0] = 0.0f;
    ys[0] = clampf(list->sections[0].y_start, -1.0f, 1.0f);
    for (int k = 0; k < m; k++) {
        float xe = clampf(list->sections[k].x_end, xs[k] + 0.002f, 1.0f);
        if (k == m - 1) xe = 1.0f;
        xs[k + 1] = xe;
        ys[k + 1] = clampf(list->sections[k].y_end, -1.0f, 1.0f);
        float dx = xs[k + 1] - xs[k];
        dk[k] = (dx > 1e-5f) ? ((ys[k + 1] - ys[k]) / dx) : 0.0f;
    }

    mk[0] = dk[0];
    mk[m] = dk[m - 1];
    for (int k = 1; k < m; k++) {
        if (dk[k - 1] * dk[k] <= 0.0f) {
            mk[k] = 0.0f; /* Zero overshoot at local extrema */
        } else {
            mk[k] = 0.5f * (dk[k - 1] + dk[k]);
        }
    }
    /* Fritsch-Carlson monotonicity clamp: alpha^2 + beta^2 <= 9 */
    for (int k = 0; k < m; k++) {
        if (fabsf(dk[k]) < 1e-6f) {
            mk[k] = 0.0f;
            mk[k + 1] = 0.0f;
        } else {
            float a = mk[k] / dk[k];
            float b = mk[k + 1] / dk[k];
            float r2 = a * a + b * b;
            if (r2 > 9.0f) {
                float tau = 3.0f / sqrtf(r2);
                mk[k]     = tau * a * dk[k];
                mk[k + 1] = tau * b * dk[k];
            }
        }
    }

    int sec = 0;
    for (int i = 0; i < WT_N; i++) {
        float ph = (float)i / (float)WT_N;
        while (sec < m - 1 && ph >= xs[sec + 1]) sec++;

        const p4_wt_section_t *s = &list->sections[sec];
        float x0 = xs[sec];
        float x1 = xs[sec + 1];
        float dx = x1 - x0;
        float t = (dx > 1e-5f) ? clampf((ph - x0) / dx, 0.0f, 1.0f) : 0.0f;
        float y0 = clampf(s->y_start, -1.0f, 1.0f);
        float y1 = clampf(s->y_end,   -1.0f, 1.0f);
        float tau = clampf(s->tension, -1.0f, 1.0f);
        float y = 0.0f;

        switch (s->type) {
            case P4_WT_SEC_TENSION: {
                float kap = (tau >= 0.0f) ? (0.92f * tau) : (3.5f * tau);
                float g = ((1.0f - kap) * t) / (1.0f - kap * t);
                y = y0 + g * (y1 - y0);
                break;
            }
            case P4_WT_SEC_SMOOTHSTEP: {
                float g = (tau <= 0.0f)
                    ? (t * t * (3.0f - 2.0f * t))
                    : (t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f));
                y = y0 + g * (y1 - y0);
                break;
            }
            case P4_WT_SEC_COSINE: {
                float gamma = powf(2.0f, tau);
                float tg = powf(t, gamma);
                float g = 0.5f * (1.0f - cosf((float)M_PI * tg));
                y = y0 + g * (y1 - y0);
                break;
            }
            case P4_WT_SEC_SINE_LOBE: {
                int lobes = (s->lobes < 1) ? 1 : ((s->lobes > 8) ? 8 : s->lobes);
                float base = y0 + t * (y1 - y0);
                float win = sinf((float)M_PI * t);
                float osc = sinf((float)M_PI * (float)lobes * t);
                y = clampf(base + tau * osc * win, -1.0f, 1.0f);
                break;
            }
            case P4_WT_SEC_PULSE_STEP: {
                float duty = 0.5f + 0.44f * tau;
                float eps = 0.025f;
                float u = clampf((t - (duty - eps)) / (2.0f * eps), 0.0f, 1.0f);
                float g = 0.5f * (1.0f - cosf((float)M_PI * u));
                y = y0 + g * (y1 - y0);
                break;
            }
            case P4_WT_SEC_TRI_PEAK: {
                float tp = 0.5f + 0.45f * tau;
                float peak = (y1 >= y0) ? 1.0f : -1.0f;
                if (t < tp) {
                    float u = t / fmaxf(tp, 1e-4f);
                    y = y0 + u * (peak - y0);
                } else {
                    float u = (t - tp) / fmaxf(1.0f - tp, 1e-4f);
                    y = peak + u * (y1 - peak);
                }
                break;
            }
            case P4_WT_SEC_MONOTONE_CUBIC:
            default: {
                float t2 = t * t;
                float t3 = t2 * t;
                float h00 =  2.0f * t3 - 3.0f * t2 + 1.0f;
                float h10 =         t3 - 2.0f * t2 + t;
                float h01 = -2.0f * t3 + 3.0f * t2;
                float h11 =         t3 -        t2;
                y = h00 * ys[sec] + h10 * dx * mk[sec] + h01 * ys[sec + 1] + h11 * dx * mk[sec + 1];
                break;
            }
        }
        out_2048[i] = clampf(y, -1.0f, 1.0f);
    }
}

/* ============================================================================
 * 3. 6-Stage Mathematical & Musical Guardrail Pipeline (Core 0)
 * ============================================================================ */

void p4_wt_guardrails_preset(p4_wt_guardrail_cfg_t *cfg, p4_wt_guard_preset_t preset)
{
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    switch (preset) {
        case P4_WT_GUARD_CRISP:
            cfg->seam_mode    = P4_WT_SEAM_CYCLIC_BRIDGE;
            cfg->seam_samples = 24;
            cfg->slew_samples = 6;
            cfg->sg_passes    = 0;
            cfg->snap_x_div   = 0;
            cfg->snap_y_div   = 0;
            cfg->symmetry     = P4_WT_SYMMETRY_NONE;
            cfg->remove_dc    = true;
            cfg->phase_align  = true;
            cfg->anti_gibbs   = true;
            cfg->norm_mode    = P4_WT_NORM_RMS;
            break;

        case P4_WT_GUARD_RAW_CHIP:
            cfg->seam_mode    = P4_WT_SEAM_CYCLIC_BRIDGE;
            cfg->seam_samples = 8;
            cfg->slew_samples = 0;
            cfg->sg_passes    = 0;
            cfg->snap_x_div   = 16;
            cfg->snap_y_div   = 8;
            cfg->symmetry     = P4_WT_SYMMETRY_NONE;
            cfg->remove_dc    = true;
            cfg->phase_align  = false;
            cfg->anti_gibbs   = false;
            cfg->norm_mode    = P4_WT_NORM_PEAK;
            break;

        case P4_WT_GUARD_SILKY:
        case P4_WT_GUARD_CUSTOM:
        default:
            cfg->seam_mode    = P4_WT_SEAM_ZERO_LOCK;
            cfg->seam_samples = 64;
            cfg->slew_samples = 10;
            cfg->sg_passes    = 2;
            cfg->snap_x_div   = 0;
            cfg->snap_y_div   = 0;
            cfg->symmetry     = P4_WT_SYMMETRY_NONE;
            cfg->remove_dc    = true;
            cfg->phase_align  = true;
            cfg->anti_gibbs   = true;
            cfg->norm_mode    = P4_WT_NORM_RMS;
            break;
    }
}

void p4_wt_apply_guardrails(float *frame_2048, const p4_wt_guardrail_cfg_t *cfg)
{
    if (!frame_2048 || !cfg) return;

    /* Stage 1a: Optional horizontal & vertical musical grid snap */
    if (cfg->snap_x_div >= 4 && cfg->snap_x_div <= 64) {
        int step = WT_N / (int)cfg->snap_x_div;
        if (step < 1) step = 1;
        for (int b = 0; b < WT_N; b += step) {
            int end = b + step;
            if (end > WT_N) end = WT_N;
            float sum = 0.0f;
            for (int i = b; i < end; i++) sum += frame_2048[i];
            float avg = sum / (float)(end - b);
            for (int i = b; i < end; i++) frame_2048[i] = avg;
        }
    }
    if (cfg->snap_y_div >= 2 && cfg->snap_y_div <= 32) {
        float q = (float)cfg->snap_y_div * 0.5f;
        for (int i = 0; i < WT_N; i++) {
            frame_2048[i] = clampf(floorf(frame_2048[i] * q + 0.5f) / q, -1.0f, 1.0f);
        }
    }

    /* Stage 1b: Optional wave symmetry */
    if (cfg->symmetry == P4_WT_SYMMETRY_MIRROR) {
        for (int i = 0; i < WT_HALF_N; i++) {
            frame_2048[WT_N - 1 - i] = frame_2048[i];
        }
    } else if (cfg->symmetry == P4_WT_SYMMETRY_INVERT) {
        for (int i = 0; i < WT_HALF_N; i++) {
            frame_2048[WT_HALF_N + i] = -frame_2048[i];
        }
    }

    /* Stage 2: Cyclic Seam Continuity (C0 + C1 across 2047 -> 0 wrap) */
    uint16_t w = cfg->seam_samples;
    if (w > 256) w = 256;
    if (cfg->seam_mode == P4_WT_SEAM_ZERO_LOCK && w >= 4) {
        for (int i = 0; i < (int)w; i++) {
            float u = (float)i / (float)w;
            float win = 0.5f * (1.0f - cosf((float)M_PI * u));
            frame_2048[i] *= win;
            frame_2048[WT_N - 1 - i] *= win;
        }
    } else if (cfg->seam_mode == P4_WT_SEAM_CYCLIC_BRIDGE && w >= 4) {
        float diff = frame_2048[0] - frame_2048[WT_N - 1];
        if (fabsf(diff) > 1e-4f) {
            float half_d = 0.5f * diff;
            for (int i = 0; i < (int)w; i++) {
                float u = (float)i / (float)w;
                float h = 1.0f - u * u * (3.0f - 2.0f * u); /* Hermite 1 -> 0 */
                frame_2048[i]            -= half_d * h;
                frame_2048[WT_N - 1 - i] += half_d * h;
            }
        }
    }

    /* Stage 3: Steep-Cliff Slew Limiter (Time-Domain Anti-Gibbs Easing) */
    if (cfg->slew_samples >= 2) {
        int sw = (cfg->slew_samples > 32) ? 32 : (int)cfg->slew_samples;
        int half_sw = sw / 2;
        memcpy(s_tmp_wave, frame_2048, WT_N * sizeof(float));
        for (int i = 0; i < WT_N; i++) {
            int prev = (i - 1 + WT_N) & (WT_N - 1);
            if (fabsf(frame_2048[i] - frame_2048[prev]) > 0.22f) {
                float y_l = frame_2048[(i - half_sw - 1 + WT_N) & (WT_N - 1)];
                float y_r = frame_2048[(i + half_sw) & (WT_N - 1)];
                for (int k = -half_sw; k <= half_sw; k++) {
                    float u = (float)(k + half_sw) / (float)(2 * half_sw);
                    float g = 0.5f * (1.0f - cosf((float)M_PI * u));
                    s_tmp_wave[(i + k + WT_N) & (WT_N - 1)] = y_l + g * (y_r - y_l);
                }
            }
        }
        memcpy(frame_2048, s_tmp_wave, WT_N * sizeof(float));
    }

    /* Stage 4: Zero-Phase Circular 7-Tap Cubic Savitzky-Golay Touch-Tremor Denoiser */
    int sg_n = (cfg->sg_passes > 4) ? 4 : (int)cfg->sg_passes;
    for (int p = 0; p < sg_n; p++) {
        const float inv21 = 1.0f / 21.0f;
        for (int i = 0; i < WT_N; i++) {
            float v = -2.0f * frame_2048[(i - 3 + WT_N) & (WT_N - 1)]
                      +3.0f * frame_2048[(i - 2 + WT_N) & (WT_N - 1)]
                      +6.0f * frame_2048[(i - 1 + WT_N) & (WT_N - 1)]
                      +7.0f * frame_2048[i]
                      +6.0f * frame_2048[(i + 1) & (WT_N - 1)]
                      +3.0f * frame_2048[(i + 2) & (WT_N - 1)]
                      -2.0f * frame_2048[(i + 3) & (WT_N - 1)];
            s_tmp_wave[i] = clampf(v * inv21, -1.0f, 1.0f);
        }
        memcpy(frame_2048, s_tmp_wave, WT_N * sizeof(float));
    }

    /* Stage 5: Exact DC Offset Removal */
    if (cfg->remove_dc) {
        double sum = 0.0;
        for (int i = 0; i < WT_N; i++) sum += (double)frame_2048[i];
        float mean = (float)(sum / (double)WT_N);
        for (int i = 0; i < WT_N; i++) frame_2048[i] -= mean;
    }

    /* Stage 6: Constant-Loudness RMS or Peak Normalization */
    if (cfg->norm_mode == P4_WT_NORM_PEAK || cfg->norm_mode == P4_WT_NORM_RMS) {
        float peak = 0.0f;
        double sum_sq = 0.0;
        for (int i = 0; i < WT_N; i++) {
            float a = fabsf(frame_2048[i]);
            if (a > peak) peak = a;
            sum_sq += (double)frame_2048[i] * (double)frame_2048[i];
        }
        if (peak > 1e-5f) {
            float scale = 0.94f / peak;
            if (cfg->norm_mode == P4_WT_NORM_RMS) {
                float rms = sqrtf((float)(sum_sq / (double)WT_N));
                if (rms > 1e-5f) {
                    float rms_scale = 0.48f / rms;
                    /* Keep peak <= 0.95 ceiling so high-crest pulses never clip */
                    scale = (rms_scale * peak > 0.95f) ? (0.95f / peak) : rms_scale;
                }
            }
            for (int i = 0; i < WT_N; i++) {
                frame_2048[i] = clampf(frame_2048[i] * scale, -0.98f, 0.98f);
            }
        }
    }
}

/* ============================================================================
 * 4. Bidirectional Harmonics & 8-Octave Anti-Gibbs FFT Mipmap Baker (Core 0)
 * ============================================================================ */

/* Per-octave Nyquist harmonic caps (Mip 0: 512 harmonics -> Mip 7: 2 harmonics) */
static const int k_mip_max_h[P4_WT_MIP_LEVELS] = { 512, 256, 128, 64, 32, 16, 8, 2 };

void p4_wt_frame_to_harmonics(const float *frame_2048, float *mag_out, float *phase_out, uint16_t num_h)
{
    if (!frame_2048 || !mag_out || num_h == 0) return;
    if (num_h > WT_HALF_N - 1) num_h = WT_HALF_N - 1;

    wt_rfft_2048(frame_2048, s_spec_re, s_spec_im);
    float max_m = 1e-6f;
    for (uint16_t h = 1; h <= num_h; h++) {
        float re = s_spec_re[h];
        float im = s_spec_im[h];
        float m = sqrtf(re * re + im * im);
        mag_out[h - 1] = m;
        if (m > max_m) max_m = m;
        if (phase_out) phase_out[h - 1] = atan2f(im, re);
    }
    float inv = 1.0f / max_m;
    for (uint16_t h = 0; h < num_h; h++) mag_out[h] *= inv;
}

void p4_wt_harmonics_to_frame(const float *mag, const float *phase, uint16_t num_h, float *out_2048)
{
    if (!mag || !out_2048) return;
    if (num_h > WT_HALF_N - 1) num_h = WT_HALF_N - 1;

    memset(s_spec_re, 0, sizeof(s_spec_re));
    memset(s_spec_im, 0, sizeof(s_spec_im));

    const float scale = (float)WT_HALF_N;
    for (uint16_t h = 1; h <= num_h; h++) {
        float m = clampf(mag[h - 1], 0.0f, 1.0f) * scale;
        /* Default phase = -pi/2 gives clean sin(k*ph) when phase == NULL */
        float ph = phase ? phase[h - 1] : (-(float)M_PI * 0.5f);
        s_spec_re[h] = m * cosf(ph);
        s_spec_im[h] = m * sinf(ph);
    }
    wt_irfft_2048(s_spec_re, s_spec_im, out_2048);

    float peak = 1e-6f;
    for (int i = 0; i < WT_N; i++) {
        float a = fabsf(out_2048[i]);
        if (a > peak) peak = a;
    }
    float inv = 0.92f / peak;
    for (int i = 0; i < WT_N; i++) out_2048[i] *= inv;
}

/* Bake one 2048-sample source frame into all 8 mip levels of target pyramid slot */
static void bake_single_frame_into_pyramid(const float *src_2048, float *pyramid_base,
                                           uint16_t num_frames, uint16_t stride,
                                           uint16_t frame_idx, bool anti_gibbs, bool phase_align)
{
    wt_rfft_2048(src_2048, s_spec_re, s_spec_im);

    /* Unconditionally zero DC (bin 0) and Nyquist (bin 1024) */
    s_spec_re[0] = 0.0f; s_spec_im[0] = 0.0f;
    s_spec_re[WT_HALF_N] = 0.0f; s_spec_im[WT_HALF_N] = 0.0f;

    /* Optional Fundamental Phase Alignment (rotates H1 to sine phase -pi/2) */
    if (phase_align) {
        float m1 = s_spec_re[1] * s_spec_re[1] + s_spec_im[1] * s_spec_im[1];
        if (m1 > 1e-4f) {
            float phi1 = atan2f(s_spec_im[1], s_spec_re[1]);
            float delta = (-(float)M_PI * 0.5f) - phi1;
            for (int k = 1; k < WT_HALF_N; k++) {
                float ang = delta * (float)k;
                float c = cosf(ang);
                float s = sinf(ang);
                float re = s_spec_re[k];
                float im = s_spec_im[k];
                s_spec_re[k] = re * c - im * s;
                s_spec_im[k] = re * s + im * c;
            }
        }
    }

    static float mip_re[WT_HALF_N + 1];
    static float mip_im[WT_HALF_N + 1];

    for (int mip = 0; mip < P4_WT_MIP_LEVELS; mip++) {
        int km = k_mip_max_h[mip];
        int shoulder_start = anti_gibbs ? (int)((float)km * 0.88f) : km;
        if (shoulder_start < 1) shoulder_start = 1;

        memset(mip_re, 0, sizeof(mip_re));
        memset(mip_im, 0, sizeof(mip_im));
        for (int k = 1; k <= km; k++) {
            float w = 1.0f;
            if (anti_gibbs && k > shoulder_start && km > shoulder_start) {
                float u = (float)(k - shoulder_start) / (float)(km - shoulder_start);
                w = 0.5f * (1.0f + cosf((float)M_PI * u));
            }
            mip_re[k] = s_spec_re[k] * w;
            mip_im[k] = s_spec_im[k] * w;
        }

        float *dst = &pyramid_base[((size_t)mip * (size_t)num_frames + (size_t)frame_idx) * (size_t)stride];
        wt_irfft_2048(mip_re, mip_im, dst);
        /* Guard sample for branchless linear lookup without wrap mask */
        if (stride > WT_N) dst[WT_N] = dst[0];
    }
}

bool p4_wt_bank_bake_mipmaps(p4_wavetable_bank_t *bank, bool anti_gibbs, bool phase_align)
{
    if (!bank || !bank->frames || bank->num_frames == 0) return false;

    uint16_t nf = bank->num_frames;
    uint16_t old_stride = bank_stride(bank);
    size_t pyr_floats = (size_t)P4_WT_MIP_LEVELS * (size_t)nf * (size_t)WT_STRIDE;

    float *new_pyr = (float *)heap_caps_aligned_calloc(64, pyr_floats, sizeof(float),
                                                       MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!new_pyr) return false;

    for (uint16_t f = 0; f < nf; f++) {
        const float *src = &bank->frames[(size_t)f * (size_t)old_stride];
        bake_single_frame_into_pyramid(src, new_pyr, nf, WT_STRIDE, f, anti_gibbs, phase_align);
    }

    if (bank->owns_mem) {
        if (bank->mip_slots[0]) free(bank->mip_slots[0]);
        if (bank->mip_slots[1]) free(bank->mip_slots[1]);
        else if (bank->mipmaps && bank->mipmaps != bank->mip_slots[0]) free(bank->mipmaps);
        else if (bank->frames && bank->frames != bank->mipmaps && bank->frames != bank->mip_slots[0]) free(bank->frames);
    }

    bank->mip_slots[0] = new_pyr;
    bank->mip_slots[1] = NULL;
    bank->active_slot  = 0;
    bank->mipmaps      = new_pyr;
    bank->frames       = new_pyr;
    bank->frame_stride = WT_STRIDE;
    bank->num_mips     = P4_WT_MIP_LEVELS;
    bank->owns_mem     = true;
    bank->edit_gen++;
    return true;
}

/* ============================================================================
 * 5. v1 Bank Lifecycle & Serum/Vital-Compatible .WAV SD Load / Save
 * ============================================================================ */

static void synth_builtin_frame(float *dst, float m)
{
    int max_h = 1 + (int)(m * 48.0f);
    if (max_h > 48) max_h = 48;
    float peak = 1e-6f;
    for (int i = 0; i < WT_N; i++) {
        float ph = (2.0f * (float)M_PI * (float)i) / (float)WT_N;
        float s = 0.0f;
        for (int h = 1; h <= max_h; h++) {
            float amp = 1.0f / (float)h;
            if (m > 0.35f && m < 0.70f && (h & 1) == 0) amp *= (1.0f - (m - 0.35f) * 2.0f);
            if (m >= 0.65f) {
                float f1 = expf(-0.08f * (float)((h - 5) * (h - 5)));
                float f2 = expf(-0.05f * (float)((h - 13) * (h - 13)));
                amp = amp * 0.4f + (f1 + 0.7f * f2) * (m - 0.65f);
            }
            s += amp * sinf(ph * (float)h);
        }
        dst[i] = s;
        if (fabsf(s) > peak) peak = fabsf(s);
    }
    float inv = 0.92f / peak;
    for (int i = 0; i < WT_N; i++) dst[i] *= inv;
}

bool p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank)
{
    if (!bank) return false;
    memset(bank, 0, sizeof(*bank));
    const uint16_t nf = 16;
    const size_t pyr_floats = (size_t)P4_WT_MIP_LEVELS * (size_t)nf * (size_t)WT_STRIDE;

    float *pyr = (float *)heap_caps_aligned_calloc(64, pyr_floats, sizeof(float),
                                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pyr) return false;

    bank->mip_slots[0] = pyr;
    bank->mip_slots[1] = NULL;
    bank->active_slot  = 0;
    bank->mipmaps      = pyr;
    bank->frames       = pyr;
    bank->num_frames   = nf;
    bank->num_mips     = P4_WT_MIP_LEVELS;
    bank->frame_stride = WT_STRIDE;
    bank->owns_mem     = true;
    bank->edit_gen     = 1;

    for (uint16_t f = 0; f < nf; f++) {
        synth_builtin_frame(s_tmp_wave, (float)f / (float)(nf - 1u));
        bake_single_frame_into_pyramid(s_tmp_wave, pyr, nf, WT_STRIDE, f, true, true);
    }
    return true;
}

bool p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path)
{
    if (!bank || !wav_path) return false;
    p4_wav_sample_t wav = {0};
    if (p4_sd_scan_wav_dir(wav_path, &wav, 1, 4 * 1024 * 1024) > 0 &&
        wav.loaded && wav.pcm && wav.num_frames >= WT_N) {
        p4_wt_bank_free(bank);
        bank->frames       = wav.pcm;
        bank->mipmaps      = NULL;
        bank->num_frames   = (uint16_t)(wav.num_frames / WT_N);
        if (bank->num_frames > P4_WT_MAX_FRAMES) bank->num_frames = P4_WT_MAX_FRAMES;
        bank->num_mips     = 1;
        bank->frame_stride = WT_N;
        bank->owns_mem     = true;
        /* Automatically bake 8-octave anti-Gibbs mipmaps for alias-free playback! */
        p4_wt_bank_bake_mipmaps(bank, true, false);
        return true;
    }
    return false;
}

bool p4_wt_bank_save_sd_wav(const p4_wavetable_bank_t *bank, const char *wav_path)
{
    if (!bank || !wav_path || bank->num_frames == 0) return false;
    FILE *fp = fopen(wav_path, "wb");
    if (!fp) return false;

    uint32_t total_samples = (uint32_t)bank->num_frames * (uint32_t)WT_N;
    uint32_t data_bytes    = total_samples * 2u;
    /* Standard Serum/Vital clm chunk: "<!>2048 01000000 wavetable (p4-synth)" */
    const char clm_payload[38] = "<!>2048 01000000 wavetable (p4-synth)";
    uint32_t clm_size = 38;
    uint32_t riff_size = 4u + (8u + 16u) + (8u + clm_size) + (8u + data_bytes);

    uint8_t hdr[44] = {
        'R','I','F','F', 0,0,0,0, 'W','A','V','E',
        'f','m','t',' ', 16,0,0,0, 1,0, 1,0,
        0x44,0xAC,0,0, 0x88,0x58,1,0, 2,0, 16,0, /* 44100 Hz mono 16-bit PCM */
        'c','l','m',' ', 0,0,0,0
    };
    memcpy(&hdr[4],  &riff_size, 4);
    memcpy(&hdr[40], &clm_size,  4);
    fwrite(hdr, 1, sizeof(hdr), fp);
    fwrite(clm_payload, 1, clm_size, fp);

    uint8_t data_hdr[8] = { 'd','a','t','a', 0,0,0,0 };
    memcpy(&data_hdr[4], &data_bytes, 4);
    fwrite(data_hdr, 1, 8, fp);

    static int16_t chunk[256];
    for (uint16_t f = 0; f < bank->num_frames; f++) {
        const float *src = p4_wt_bank_frame_ptr(bank, 0, f);
        for (int i = 0; i < WT_N; i += 256) {
            for (int k = 0; k < 256; k++) {
                float s = clampf(src[i + k], -1.0f, 1.0f);
                chunk[k] = (int16_t)(s * 32767.0f);
            }
            fwrite(chunk, sizeof(int16_t), 256, fp);
        }
    }
    fclose(fp);
    return true;
}

void p4_wt_bank_free(p4_wavetable_bank_t *bank)
{
    if (bank && bank->owns_mem) {
        if (bank->mip_slots[0]) free(bank->mip_slots[0]);
        if (bank->mip_slots[1]) free(bank->mip_slots[1]);
        if (bank->mipmaps && bank->mipmaps != bank->mip_slots[0] && bank->mipmaps != bank->mip_slots[1]) {
            free(bank->mipmaps);
        } else if (bank->frames && bank->frames != bank->mipmaps &&
                   bank->frames != bank->mip_slots[0] && bank->frames != bank->mip_slots[1]) {
            free(bank->frames);
        }
    }
    if (bank) memset(bank, 0, sizeof(*bank));
}

/* ============================================================================
 * 6. Double-Buffered Live-Editable Wavetable Workspace (Core 0 -> Core 1)
 * ============================================================================ */

bool p4_wt_editable_init(p4_wt_editable_t *ed, uint16_t num_frames)
{
    if (!ed) return false;
    memset(ed, 0, sizeof(*ed));
    if (num_frames < 2) num_frames = 2;
    if (num_frames > 64) num_frames = 64;

    const size_t pyr_floats = (size_t)P4_WT_MIP_LEVELS * (size_t)num_frames * (size_t)WT_STRIDE;
    float *slot0 = (float *)heap_caps_aligned_calloc(64, pyr_floats, sizeof(float),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *slot1 = (float *)heap_caps_aligned_calloc(64, pyr_floats, sizeof(float),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *raw   = (float *)heap_caps_aligned_calloc(64, (size_t)num_frames * WT_N, sizeof(float),
                                                     MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    p4_wt_section_list_t *secs = (p4_wt_section_list_t *)heap_caps_calloc(
        num_frames, sizeof(p4_wt_section_list_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    if (!slot0 || !slot1 || !raw || !secs) {
        free(slot0); free(slot1); free(raw); free(secs);
        return false;
    }

    ed->bank.mip_slots[0] = slot0;
    ed->bank.mip_slots[1] = slot1;
    ed->bank.active_slot  = 0;
    ed->bank.mipmaps      = slot0;
    ed->bank.frames       = slot0;
    ed->bank.num_frames   = num_frames;
    ed->bank.num_mips     = P4_WT_MIP_LEVELS;
    ed->bank.frame_stride = WT_STRIDE;
    ed->bank.owns_mem     = true;
    ed->bank.edit_gen     = 1;

    ed->raw_frames     = raw;
    ed->sec_lists      = secs;
    ed->guard_preset   = P4_WT_GUARD_SILKY;
    p4_wt_guardrails_preset(&ed->guardrails, P4_WT_GUARD_SILKY);
    ed->selected_frame = 0;
    ed->initialized    = true;

    p4_wt_editable_load_factory_bank(ed, 0);
    return true;
}

void p4_wt_editable_free(p4_wt_editable_t *ed)
{
    if (!ed) return;
    p4_wt_bank_free(&ed->bank);
    free(ed->raw_frames);
    free(ed->sec_lists);
    memset(ed, 0, sizeof(*ed));
}

/* Per-frame double buffering swaps ed->bank.frame_slot[f] directly (zero 1 MB memcpy) */

bool p4_wt_editable_commit_frame(p4_wt_editable_t *ed, uint16_t frame_idx)
{
    if (!ed || !ed->initialized || frame_idx >= ed->bank.num_frames) return false;

    /* Per-frame double buffering: bake ONLY this frame into its inactive slot (ZERO 1 MB memcpy!) */
    uint8_t cur  = ed->bank.frame_slot[frame_idx] & 1u;
    uint8_t next = cur ^ 1u;

    static float work[WT_N];
    memcpy(work, &ed->raw_frames[(size_t)frame_idx * WT_N], WT_N * sizeof(float));
    p4_wt_apply_guardrails(work, &ed->guardrails);

    bake_single_frame_into_pyramid(work, ed->bank.mip_slots[next], ed->bank.num_frames,
                                   WT_STRIDE, frame_idx,
                                   ed->guardrails.anti_gibbs, ed->guardrails.phase_align);

    ed->bank.frame_slot[frame_idx] = next;
    __sync_synchronize();
    ed->bank.edit_gen++;

    if (frame_idx == ed->selected_frame) {
        p4_wt_editable_sync_harmonics(ed, frame_idx);
    }
    return true;
}

bool p4_wt_editable_commit_sections(p4_wt_editable_t *ed, uint16_t frame_idx)
{
    if (!ed || !ed->initialized || frame_idx >= ed->bank.num_frames) return false;
    p4_wt_eval_sections(&ed->sec_lists[frame_idx], &ed->raw_frames[(size_t)frame_idx * WT_N]);
    return p4_wt_editable_commit_frame(ed, frame_idx);
}

bool p4_wt_editable_commit_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx)
{
    if (!ed || !ed->initialized || frame_idx >= ed->bank.num_frames) return false;
    p4_wt_harmonics_to_frame(ed->harm_mag, ed->harm_phase, P4_WT_EDIT_HARMONICS,
                             &ed->raw_frames[(size_t)frame_idx * WT_N]);
    return p4_wt_editable_commit_frame(ed, frame_idx);
}

void p4_wt_editable_sync_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx)
{
    if (!ed || !ed->initialized || frame_idx >= ed->bank.num_frames) return;
    const float *baked = p4_wt_bank_frame_ptr(&ed->bank, 0, frame_idx);
    if (baked) {
        p4_wt_frame_to_harmonics(baked, ed->harm_mag, ed->harm_phase, P4_WT_EDIT_HARMONICS);
    }
}

bool p4_wt_editable_load_preset(p4_wt_editable_t *ed, uint16_t frame_idx, p4_wt_section_preset_t preset)
{
    if (!ed || !ed->initialized || frame_idx >= ed->bank.num_frames) return false;
    p4_wt_sections_preset(&ed->sec_lists[frame_idx], preset);
    return p4_wt_editable_commit_sections(ed, frame_idx);
}

void p4_wt_editable_set_guard_preset(p4_wt_editable_t *ed, p4_wt_guard_preset_t preset)
{
    if (!ed || !ed->initialized) return;
    ed->guard_preset = preset;
    p4_wt_guardrails_preset(&ed->guardrails, preset);
    p4_wt_editable_commit_frame(ed, ed->selected_frame);
}

bool p4_wt_editable_copy_frame(p4_wt_editable_t *ed, uint16_t src_frame, uint16_t dst_frame)
{
    if (!ed || !ed->initialized || src_frame >= ed->bank.num_frames || dst_frame >= ed->bank.num_frames) return false;
    memcpy(&ed->raw_frames[(size_t)dst_frame * WT_N], &ed->raw_frames[(size_t)src_frame * WT_N], WT_N * sizeof(float));
    ed->sec_lists[dst_frame] = ed->sec_lists[src_frame];
    return p4_wt_editable_commit_frame(ed, dst_frame);
}

bool p4_wt_editable_morph_fill(p4_wt_editable_t *ed, uint16_t f_start, uint16_t f_end, bool spectral)
{
    if (!ed || !ed->initialized || f_start >= ed->bank.num_frames || f_end >= ed->bank.num_frames) return false;
    if (f_start > f_end) { uint16_t t = f_start; f_start = f_end; f_end = t; }
    if (f_end <= f_start + 1u) return true;

    const float *wa = p4_wt_bank_frame_ptr(&ed->bank, 0, f_start);
    const float *wb = p4_wt_bank_frame_ptr(&ed->bank, 0, f_end);
    if (!wa || !wb) return false;

    static float mag_a[WT_HALF_N + 1], ph_a[WT_HALF_N + 1];
    static float mag_b[WT_HALF_N + 1], ph_b[WT_HALF_N + 1];
    static float re_m[WT_HALF_N + 1],  im_m[WT_HALF_N + 1];

    if (spectral) {
        wt_rfft_2048(wa, s_spec_re, s_spec_im);
        for (int k = 0; k <= WT_HALF_N; k++) {
            mag_a[k] = sqrtf(s_spec_re[k] * s_spec_re[k] + s_spec_im[k] * s_spec_im[k]);
            ph_a[k]  = atan2f(s_spec_im[k], s_spec_re[k]);
        }
        wt_rfft_2048(wb, s_spec_re, s_spec_im);
        for (int k = 0; k <= WT_HALF_N; k++) {
            mag_b[k] = sqrtf(s_spec_re[k] * s_spec_re[k] + s_spec_im[k] * s_spec_im[k]);
            ph_b[k]  = atan2f(s_spec_im[k], s_spec_re[k]);
        }
    }

    static float work[WT_N];
    float span = (float)(f_end - f_start);
    for (uint16_t f = f_start + 1u; f < f_end; f++) {
        float t = (float)(f - f_start) / span;
        if (!spectral) {
            for (int i = 0; i < WT_N; i++) {
                work[i] = wa[i] + t * (wb[i] - wa[i]);
            }
        } else {
            re_m[0] = 0.0f; im_m[0] = 0.0f;
            re_m[WT_HALF_N] = 0.0f; im_m[WT_HALF_N] = 0.0f;
            for (int k = 1; k < WT_HALF_N; k++) {
                float mk = mag_a[k] + t * (mag_b[k] - mag_a[k]);
                float dph = ph_b[k] - ph_a[k];
                while (dph >  (float)M_PI) dph -= 2.0f * (float)M_PI;
                while (dph < -(float)M_PI) dph += 2.0f * (float)M_PI;
                float pk = ph_a[k] + t * dph;
                re_m[k] = mk * cosf(pk);
                im_m[k] = mk * sinf(pk);
            }
            wt_irfft_2048(re_m, im_m, work);
        }
        memcpy(&ed->raw_frames[(size_t)f * WT_N], work, WT_N * sizeof(float));
        p4_wt_apply_guardrails(work, &ed->guardrails);
        uint8_t next_s = (ed->bank.frame_slot[f] & 1u) ^ 1u;
        bake_single_frame_into_pyramid(work, ed->bank.mip_slots[next_s], ed->bank.num_frames,
                                       WT_STRIDE, f,
                                       ed->guardrails.anti_gibbs, ed->guardrails.phase_align);
        ed->bank.frame_slot[f] = next_s;
    }

    __sync_synchronize();
    ed->bank.edit_gen++;
    p4_wt_editable_sync_harmonics(ed, ed->selected_frame);
    return true;
}

bool p4_wt_editable_load_factory_bank(p4_wt_editable_t *ed, uint8_t bank_idx)
{
    if (!ed || !ed->initialized) return false;
    uint16_t nf = ed->bank.num_frames;
    static const p4_wt_section_preset_t k_banks[4][4] = {
        /* 0: Analog Morph */  { P4_WT_PRESET_SINE, P4_WT_PRESET_SUB_TRI, P4_WT_PRESET_WARM_SAW, P4_WT_PRESET_ASYM_PULSE },
        /* 1: Formant/Vocal */ { P4_WT_PRESET_SINE, P4_WT_PRESET_FORMANT_PINCH, P4_WT_PRESET_VOCAL_VOWEL, P4_WT_PRESET_SHARKFIN },
        /* 2: FM / Metallic */ { P4_WT_PRESET_SUB_TRI, P4_WT_PRESET_FM_PLUCK, P4_WT_PRESET_FOLDED_ROAR, P4_WT_PRESET_REESE_NOTCH },
        /* 3: Chip / Growl */  { P4_WT_PRESET_NES_PULSE25, P4_WT_PRESET_STAIRS_4BIT, P4_WT_PRESET_REESE_NOTCH, P4_WT_PRESET_FOLDED_ROAR },
    };
    const p4_wt_section_preset_t *keys = k_banks[bank_idx & 3u];
    uint16_t k0 = 0;
    uint16_t k1 = (uint16_t)(nf / 3u);
    uint16_t k2 = (uint16_t)((2u * nf) / 3u);
    uint16_t k3 = (uint16_t)(nf - 1u);

    p4_wt_editable_load_preset(ed, k0, keys[0]);
    p4_wt_editable_load_preset(ed, k1, keys[1]);
    p4_wt_editable_load_preset(ed, k2, keys[2]);
    p4_wt_editable_load_preset(ed, k3, keys[3]);

    bool use_spec = (bank_idx != 3);
    p4_wt_editable_morph_fill(ed, k0, k1, use_spec);
    p4_wt_editable_morph_fill(ed, k1, k2, use_spec);
    p4_wt_editable_morph_fill(ed, k2, k3, use_spec);
    p4_wt_editable_sync_harmonics(ed, ed->selected_frame);
    return true;
}

/* ============================================================================
 * 7. Core 1 Extreme-Optimized Warp, Trilinear Lookup & 7x Stereo Unison
 * ============================================================================ */

static inline IRAM_ATTR float sample_frame_guard(const float *frame, float ph01, uint16_t stride)
{
    float idx_f = ph01 * (float)WT_N;
    uint32_t i0 = (uint32_t)idx_f & (WT_N - 1u);
    float frac = idx_f - (float)(int32_t)idx_f;
    if (frac < 0.0f) frac += 1.0f;
    if (stride > WT_N) {
        return frame[i0] + frac * (frame[i0 + 1u] - frame[i0]);
    }
    uint32_t i1 = (i0 + 1u) & (WT_N - 1u);
    return frame[i0] + frac * (frame[i1] - frame[i0]);
}

static inline IRAM_ATTR float wt_poly_blep(float t, float dt)
{
    if (dt <= 0.0f) return 0.0f;
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

/* Evaluate one warped sample from two pre-hoisted frame pointers (zero libm, IRAM) */
static inline IRAM_ATTR float eval_warped_pair(const float *f0, const float *f1, float ffrac,
                                               uint16_t stride, float ph, float dphi,
                                               p4_wt_warp_mode_t mode, float warp, float fm_sample)
{
    float out = 0.0f;
    float w_abs = fabsf(warp);

    if (mode == P4_WT_WARP_NONE || (w_abs < 0.005f && mode != P4_WT_WARP_FM_PM)) {
        float s0 = sample_frame_guard(f0, ph, stride);
        float s1 = sample_frame_guard(f1, ph, stride);
        return s0 + ffrac * (s1 - s0);
    }

    switch (mode) {
        case P4_WT_WARP_BEND: {
            /* Bipolar Asym +/- (compatible with v1 0..1) */
            float k = clampf(0.15f + 0.70f * (0.5f + 0.5f * warp), 0.08f, 0.92f);
            float wp = (ph < k) ? (0.5f * ph / k) : (0.5f + 0.5f * (ph - k) / (1.0f - k));
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            out = s0 + ffrac * (s1 - s0);
            break;
        }
        case P4_WT_WARP_BEND_PINCH: {
            /* Symmetric rational pinch/expand around center 0.5 (zero powf!) */
            float u = (ph - 0.5f) * 2.0f; /* -1..+1 */
            float au = fabsf(u);
            float kap = (warp >= 0.0f) ? (0.88f * warp) : (2.8f * warp);
            float g = ((1.0f - kap) * au) / (1.0f - kap * au);
            float wp = 0.5f + 0.5f * ((u >= 0.0f) ? g : -g);
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            out = s0 + ffrac * (s1 - s0);
            break;
        }
        case P4_WT_WARP_MIRROR: {
            float mir = 1.0f - fabsf(2.0f * ph - 1.0f);
            float wp = ph + w_abs * (mir - ph);
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            out = s0 + ffrac * (s1 - s0);
            break;
        }
        case P4_WT_WARP_SYNC: {
            float ratio = 1.0f + w_abs * 6.0f;
            float sph = ph * ratio;
            float wp = sph - (float)(int32_t)sph;
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            out = s0 + ffrac * (s1 - s0) - wt_poly_blep(ph, dphi) * 0.25f;
            break;
        }
        case P4_WT_WARP_SYNC_WIN: {
            /* Windowed Hard-Sync: half-sine window zeroes both boundaries -> 100% click-free */
            float ratio = 1.0f + w_abs * 7.0f;
            float sph = ph * ratio;
            float wp = sph - (float)(int32_t)sph;
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            float win = p4_fast_sin_turns(0.5f * ph);
            out = (s0 + ffrac * (s1 - s0)) * win;
            break;
        }
        case P4_WT_WARP_PWM: {
            float duty = clampf(1.0f - 0.88f * w_abs, 0.10f, 1.0f);
            if (ph < duty) {
                float wp = ph / duty;
                float s0 = sample_frame_guard(f0, wp, stride);
                float s1 = sample_frame_guard(f1, wp, stride);
                out = s0 + ffrac * (s1 - s0);
            } else {
                out = 0.0f;
            }
            break;
        }
        case P4_WT_WARP_FLIP: {
            float s0 = sample_frame_guard(f0, ph, stride);
            float s1 = sample_frame_guard(f1, ph, stride);
            out = s0 + ffrac * (s1 - s0);
            float thresh = 1.0f - 0.90f * w_abs;
            if (ph > thresh) out = -out;
            break;
        }
        case P4_WT_WARP_FOLD: {
            /* 2x oversampled wavefolder using internal SRAM sine LUT */
            float gain = 1.0f + w_abs * 4.8f;
            float s0 = sample_frame_guard(f0, ph, stride);
            float s1 = sample_frame_guard(f1, ph, stride);
            float v0 = s0 + ffrac * (s1 - s0);
            float ph_mid = ph + 0.5f * dphi;
            if (ph_mid >= 1.0f) ph_mid -= 1.0f;
            float m0 = sample_frame_guard(f0, ph_mid, stride);
            float m1 = sample_frame_guard(f1, ph_mid, stride);
            float vm = m0 + ffrac * (m1 - m0);
            out = 0.5f * (p4_fast_sin_rad(v0 * gain) + p4_fast_sin_rad(vm * gain));
            break;
        }
        case P4_WT_WARP_FM_PM: {
            /* Through-zero audio-rate Phase Modulation */
            float wp = ph + warp * 0.75f * fm_sample;
            int32_t k = (int32_t)wp - (wp < 0.0f ? 1 : 0);
            wp -= (float)k;
            float s0 = sample_frame_guard(f0, wp, stride);
            float s1 = sample_frame_guard(f1, wp, stride);
            out = s0 + ffrac * (s1 - s0);
            break;
        }
        case P4_WT_WARP_QUANTIZE: {
            float s0 = sample_frame_guard(f0, ph, stride);
            float s1 = sample_frame_guard(f1, ph, stride);
            float raw = s0 + ffrac * (s1 - s0);
            float q = 2.0f + (1.0f - w_abs) * 18.0f;
            float crushed = floorf(raw * q + 0.5f) / q;
            out = raw + w_abs * (crushed - raw);
            break;
        }
        default: {
            float s0 = sample_frame_guard(f0, ph, stride);
            float s1 = sample_frame_guard(f1, ph, stride);
            out = s0 + ffrac * (s1 - s0);
            break;
        }
    }
    return out;
}

static inline IRAM_ATTR int select_mip_level(float dphi, uint8_t num_mips)
{
    if (num_mips < P4_WT_MIP_LEVELS) return 0;
    /* dphi = freq / 48000; Mip 0 handles <= 46.8 Hz (512 harm), Mip 7 handles > 3000 Hz (2 harm) */
    if      (dphi > 0.0625f)     return 7;
    else if (dphi > 0.03125f)    return 6;
    else if (dphi > 0.015625f)   return 5;
    else if (dphi > 0.0078125f)  return 4;
    else if (dphi > 0.00390625f) return 3;
    else if (dphi > 0.001953125f)return 2;
    else if (dphi > 0.0009765625f)return 1;
    return 0;
}

/* v1 Compatible single-sample oscillator */
void p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate)
{
    memset(osc, 0, sizeof(*osc));
    osc->bank = bank;
    osc->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
}

float IRAM_ATTR p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz)
{
    if (!osc || !osc->bank || !osc->bank->frames || osc->bank->num_frames == 0) return 0.0f;

    float dphi = clampf(freq_hz / osc->sr, 0.0f, 0.45f);
    uint16_t stride = bank_stride(osc->bank);
    int mip = select_mip_level(dphi, osc->bank->num_mips);
    const float *base_lvl = osc->bank->mipmaps
        ? &osc->bank->mipmaps[(size_t)mip * (size_t)osc->bank->num_frames * (size_t)stride]
        : osc->bank->frames;

    float mf = clampf(osc->morph, 0.0f, 1.0f) * (float)(osc->bank->num_frames - 1u);
    uint16_t f0 = (uint16_t)mf;
    uint16_t f1 = (f0 + 1u < osc->bank->num_frames) ? (f0 + 1u) : f0;
    float ffrac = mf - (float)f0;

    float out = eval_warped_pair(&base_lvl[(size_t)f0 * stride], &base_lvl[(size_t)f1 * stride],
                                 ffrac, stride, osc->phase, dphi, osc->warp_mode, osc->warp, 0.0f);

    osc->phase += dphi;
    if (osc->phase >= 1.0f) osc->phase -= 1.0f;
    return out;
}

/* ============================================================================
 * 8. v2 Cache-Coherent 7x Stereo Unison + Sub Voice (Core 1 IRAM)
 * ============================================================================ */

static void recompute_unison_tables(p4_wt_voice_t *v)
{
    int u = v->unison_voices;
    if (u < 1) u = 1;
    if (u > P4_WT_MAX_UNISON) u = P4_WT_MAX_UNISON;
    v->unison_voices = (uint8_t)u;

    if (u == 1) {
        v->u_ratio[0] = 1.0f;
        v->u_pan_l[0] = 1.0f;
        v->u_pan_r[0] = 1.0f;
        v->unison_dirty = false;
        return;
    }

    float det = clampf(v->detune_cents, 0.0f, 100.0f);
    float spr = clampf(v->stereo_spread, 0.0f, 1.0f);
    float blend = clampf(v->center_blend, 0.1f, 1.0f);
    float norm_energy = 0.0f;

    for (int i = 0; i < u; i++) {
        float pos = (2.0f * (float)i / (float)(u - 1)) - 1.0f; /* -1 .. +1 */
        float apos = fabsf(pos);
        float d_norm = pos;
        if (v->detune_curve == P4_WT_DETUNE_SUPER) {
            d_norm = (pos >= 0.0f ? 1.0f : -1.0f) * (0.35f * apos + 0.65f * apos * apos);
        } else if (v->detune_curve == P4_WT_DETUNE_EXP) {
            d_norm = (pos >= 0.0f ? 1.0f : -1.0f) * (apos * apos * apos);
        }
        float cents = d_norm * det;
        v->u_ratio[i] = p4_fast_exp2f(cents * (1.0f / 1200.0f));

        /* Constant-power stereo spread + center weight */
        float pan = 0.5f + 0.5f * pos * spr; /* 0=L .. 1=R */
        float w = (apos < 0.05f) ? 1.0f : blend;
        float pl = w * p4_fast_cos_turns(0.25f * pan);
        float pr = w * p4_fast_sin_turns(0.25f * pan);
        v->u_pan_l[i] = pl;
        v->u_pan_r[i] = pr;
        norm_energy += 0.5f * (pl * pl + pr * pr);
    }

    float inv = (norm_energy > 1e-4f) ? (1.0f / sqrtf(norm_energy)) : 1.0f;
    for (int i = 0; i < u; i++) {
        v->u_pan_l[i] *= inv;
        v->u_pan_r[i] *= inv;
    }
    v->unison_dirty = false;
}

void p4_wt_voice_init(p4_wt_voice_t *v, const p4_wavetable_bank_t *bank, float sample_rate)
{
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->bank          = bank;
    v->sr            = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    v->inv_sr        = 1.0f / v->sr;
    v->unison_voices = 1;
    v->detune_cents  = 14.0f;
    v->detune_curve  = P4_WT_DETUNE_SUPER;
    v->stereo_spread = 0.75f;
    v->center_blend  = 0.85f;
    v->phase_rand    = 0.50f;
    v->sub_shape     = P4_WT_SUB_OFF;
    v->sub_octave    = -1;
    v->sub_level     = 0.0f;
    v->seen_gen      = bank ? bank->edit_gen : 0u;
    v->prev_slot     = bank ? (bank->active_slot & 1u) : 0u;
    v->unison_dirty  = true;
    recompute_unison_tables(v);
}

void p4_wt_voice_set_unison(p4_wt_voice_t *v, uint8_t voices, float detune_cents,
                            p4_wt_detune_curve_t curve, float spread, float center_blend)
{
    if (!v) return;
    if (voices < 1) voices = 1;
    if (voices > P4_WT_MAX_UNISON) voices = P4_WT_MAX_UNISON;
    if (v->unison_voices != voices || fabsf(v->detune_cents - detune_cents) > 0.05f ||
        v->detune_curve != curve || fabsf(v->stereo_spread - spread) > 0.005f ||
        fabsf(v->center_blend - center_blend) > 0.005f) {
        v->unison_voices = voices;
        v->detune_cents  = detune_cents;
        v->detune_curve  = curve;
        v->stereo_spread = spread;
        v->center_blend  = center_blend;
        v->unison_dirty  = true;
    }
}

void p4_wt_voice_note_on(p4_wt_voice_t *v, float freq_hz, uint32_t rng_seed)
{
    (void)freq_hz;
    if (!v) return;
    uint32_t s = rng_seed ? rng_seed : 0x9E3779B9u;
    float pr = clampf(v->phase_rand, 0.0f, 1.0f);
    for (int i = 0; i < P4_WT_MAX_UNISON; i++) {
        s ^= s << 13; s ^= s >> 17; s ^= s << 5;
        /* Keep lane 0 near phase 0 for consistent attack punch; spread outer lanes */
        v->u_ph[i] = (i == 0 && pr < 0.85f) ? 0u : (uint32_t)((double)s * (double)pr);
    }
    v->sub_ph = 0u;
}

static inline IRAM_ATTR float eval_sub_sample(p4_wt_sub_shape_t shape, uint32_t ph32, float dphi)
{
    float ph = (float)ph32 * 2.3283064365e-10f;
    switch (shape) {
        case P4_WT_SUB_SINE:  return p4_fast_sin_ph32(ph32);
        case P4_WT_SUB_TRI:   return (ph < 0.5f) ? (4.0f * ph - 1.0f) : (3.0f - 4.0f * ph);
        case P4_WT_SUB_SAW:   return (2.0f * ph - 1.0f) - wt_poly_blep(ph, dphi);
        case P4_WT_SUB_PULSE: {
            float y = (ph < 0.5f) ? 1.0f : -1.0f;
            float ph2 = ph + 0.5f;
            if (ph2 >= 1.0f) ph2 -= 1.0f;
            return y + wt_poly_blep(ph, dphi) - wt_poly_blep(ph2, dphi);
        }
        default: return 0.0f;
    }
}

void IRAM_ATTR p4_wt_voice_process_block(p4_wt_voice_t *v, float freq_hz, const float *fm_in,
                                         float *out_l, float *out_r, size_t nframes, bool accumulate)
{
    if (!v || !out_l || !out_r || nframes == 0) return;
    if (!accumulate) {
        memset(out_l, 0, nframes * sizeof(float));
        memset(out_r, 0, nframes * sizeof(float));
    }
    const p4_wavetable_bank_t *bank = v->bank;
    if (!bank || !bank->frames || bank->num_frames == 0) return;

    if (v->unison_dirty) recompute_unison_tables(v);

    /* Block-hoisted mipmap & per-frame double-buffered pointers (L1 D-Cache resident!) */
    float dphi = clampf(freq_hz * v->inv_sr, 0.0f, 0.45f);
    uint16_t stride = bank_stride(bank);
    int mip = select_mip_level(dphi, bank->num_mips);
    size_t mip_off = (size_t)mip * (size_t)bank->num_frames * (size_t)stride;

    float mf = clampf(v->morph, 0.0f, 1.0f) * (float)(bank->num_frames - 1u);
    uint16_t f0 = (uint16_t)mf;
    uint16_t f1 = (f0 + 1u < bank->num_frames) ? (f0 + 1u) : f0;
    float ffrac = (v->morph_mode == P4_WT_MORPH_STEP) ? 0.0f : (mf - (float)f0);
    if (f0 == f1) ffrac = 0.0f;

    const float *pf0 = NULL, *pf1 = NULL;
    const float *old_pf0 = NULL, *old_pf1 = NULL;
    bool dual = (bank->mip_slots[0] != NULL && bank->mip_slots[1] != NULL);
    if (dual) {
        uint8_t s0 = bank->frame_slot[f0] & 1u;
        uint8_t s1 = bank->frame_slot[f1] & 1u;
        pf0 = &bank->mip_slots[s0][mip_off + (size_t)f0 * stride];
        pf1 = &bank->mip_slots[s1][mip_off + (size_t)f1 * stride];
        old_pf0 = &bank->mip_slots[s0 ^ 1u][mip_off + (size_t)f0 * stride];
        old_pf1 = &bank->mip_slots[s1 ^ 1u][mip_off + (size_t)f1 * stride];
    } else {
        const float *cur_pyr = bank->mipmaps ? bank->mipmaps : bank->frames;
        const float *cur_lvl = (bank->num_mips > 1) ? &cur_pyr[mip_off] : cur_pyr;
        pf0 = &cur_lvl[(size_t)f0 * stride];
        pf1 = &cur_lvl[(size_t)f1 * stride];
    }

    uint32_t gen = bank->edit_gen;
    bool do_xfade = false;
    if (gen != v->seen_gen) {
        v->seen_gen = gen;
        do_xfade = dual;
    }

    const int u_cnt = v->unison_voices;
    uint32_t u_inc[8] __attribute__((aligned(16)));
    for (int u = 0; u < u_cnt; u++) {
        float du = clampf(dphi * v->u_ratio[u], 0.0f, 0.45f);
        u_inc[u] = (uint32_t)(du * 4294967296.0f);
    }

    const p4_wt_warp_mode_t wmode = v->warp_mode;
    const float warp = v->warp;
    const bool no_warp = (wmode == P4_WT_WARP_NONE) || (fabsf(warp) < 0.005f && wmode != P4_WT_WARP_FM_PM);
    const bool single_f = (ffrac < 0.001f);
    const bool has_guard = (stride > WT_N);
    const bool has_sub = (v->sub_shape != P4_WT_SUB_OFF && v->sub_level > 0.001f);
    float sub_dphi = dphi * ((v->sub_octave <= -2) ? 0.25f : ((v->sub_octave == -1) ? 0.5f : 1.0f));
    uint32_t sub_inc = (uint32_t)(sub_dphi * 4294967296.0f);
    const float sub_lvl = v->sub_level;
    const float inv_n = 1.0f / (float)nframes;

    if (no_warp && has_guard && !do_xfade) {
        /* Ultra-fast branchless Q0.32 inner loop (zero float phase conversion, zero warp switch) */
        for (size_t i = 0; i < nframes; i++) {
            float acc_l = 0.0f, acc_r = 0.0f;
            for (int u = 0; u < u_cnt; u++) {
                uint32_t ph32 = v->u_ph[u];
                uint32_t i0   = ph32 >> 21;
                float    frac = (float)(ph32 & 0x1FFFFFu) * 4.76837158e-7f;
                float s = pf0[i0] + frac * (pf0[i0 + 1u] - pf0[i0]);
                if (!single_f) {
                    float s1 = pf1[i0] + frac * (pf1[i0 + 1u] - pf1[i0]);
                    s += ffrac * (s1 - s);
                }
                acc_l += s * v->u_pan_l[u];
                acc_r += s * v->u_pan_r[u];
                v->u_ph[u] = ph32 + u_inc[u];
            }
            if (has_sub) {
                float sub = eval_sub_sample(v->sub_shape, v->sub_ph, sub_dphi) * sub_lvl;
                acc_l += sub; acc_r += sub;
                v->sub_ph += sub_inc;
            }
            out_l[i] += acc_l;
            out_r[i] += acc_r;
        }
        return;
    }

    for (size_t i = 0; i < nframes; i++) {
        float fm_s = fm_in ? fm_in[i] : 0.0f;
        float acc_l = 0.0f;
        float acc_r = 0.0f;

        for (int u = 0; u < u_cnt; u++) {
            float ph = (float)v->u_ph[u] * 2.3283064365e-10f;
            float s = eval_warped_pair(pf0, pf1, ffrac, stride, ph, dphi, wmode, warp, fm_s);
            if (do_xfade) {
                float s_old = eval_warped_pair(old_pf0, old_pf1, ffrac, stride, ph, dphi, wmode, warp, fm_s);
                float alpha = (float)(i + 1u) * inv_n;
                s = s_old + alpha * (s - s_old);
            }
            acc_l += s * v->u_pan_l[u];
            acc_r += s * v->u_pan_r[u];
            v->u_ph[u] += u_inc[u];
        }

        if (has_sub) {
            float sub = eval_sub_sample(v->sub_shape, v->sub_ph, sub_dphi) * sub_lvl;
            acc_l += sub;
            acc_r += sub;
            v->sub_ph += sub_inc;
        }

        out_l[i] += acc_l;
        out_r[i] += acc_r;
    }
}

void p4_wt_preview_warped_cycle(const p4_wavetable_bank_t *bank, float morph,
                                p4_wt_warp_mode_t warp_mode, float warp,
                                float *out_pts, int num_pts)
{
    if (!bank || !bank->frames || bank->num_frames == 0 || !out_pts || num_pts <= 0) return;
    uint16_t stride = bank_stride(bank);
    float mf = clampf(morph, 0.0f, 1.0f) * (float)(bank->num_frames - 1u);
    uint16_t f0 = (uint16_t)mf;
    uint16_t f1 = (f0 + 1u < bank->num_frames) ? (f0 + 1u) : f0;
    float ffrac = mf - (float)f0;
    const float *pf0 = p4_wt_bank_frame_ptr(bank, 0, f0);
    const float *pf1 = p4_wt_bank_frame_ptr(bank, 0, f1);
    if (!pf0 || !pf1) return;

    float dphi = 1.0f / (float)num_pts;
    for (int i = 0; i < num_pts; i++) {
        float ph = (float)i * dphi;
        float fm_demo = sinf(2.0f * (float)M_PI * ph);
        out_pts[i] = clampf(eval_warped_pair(pf0, pf1, ffrac, stride, ph, dphi, warp_mode, warp, fm_demo), -1.0f, 1.0f);
    }
}

/* ============================================================================
 * 9. Human-Readable UI Labels
 * ============================================================================ */

const char *p4_wt_warp_name(p4_wt_warp_mode_t mode)
{
    static const char *k_names[P4_WT_WARP_COUNT] = {
        "NONE", "ASYM", "SYNC", "FOLD", "PINCH",
        "MIRROR", "WIN-SYNC", "PWM", "FLIP", "FM/PM", "QUANT"
    };
    return ((int)mode >= 0 && mode < P4_WT_WARP_COUNT) ? k_names[mode] : "NONE";
}

const char *p4_wt_sec_type_name(p4_wt_sec_type_t type)
{
    static const char *k_names[P4_WT_SEC_COUNT] = {
        "TENSION", "SMOOTH", "COSINE", "SINE-LOBE", "PULSE", "TRI-PEAK", "SPLINE"
    };
    return ((int)type >= 0 && type < P4_WT_SEC_COUNT) ? k_names[type] : "TENSION";
}

const char *p4_wt_guard_name(p4_wt_guard_preset_t preset)
{
    static const char *k_names[4] = { "SILKY", "CRISP", "CHIP", "CUSTOM" };
    return ((int)preset >= 0 && preset < 4) ? k_names[preset] : "SILKY";
}

const char *p4_wt_preset_name(p4_wt_section_preset_t preset)
{
    static const char *k_names[P4_WT_PRESET_COUNT] = {
        "SINE", "WARM SAW", "ASYM PLS", "SUB TRI", "SHARKFIN", "FORMANT",
        "REESE", "FM PLUCK", "FOLD ROAR", "NES 25%", "4B STAIR", "VOWEL"
    };
    return ((int)preset >= 0 && preset < P4_WT_PRESET_COUNT) ? k_names[preset] : "SINE";
}
