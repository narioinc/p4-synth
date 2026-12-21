#include "p4synth/p4_spectral.h"
#include "p4synth/p4_display.h"

#include <string.h>
#include <math.h>
#include "esp_dsp.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * 16-Band Channel Vocoder
 * ============================================================================ */
void p4_vocoder_init(p4_vocoder_t *v, float sample_rate)
{
    memset(v, 0, sizeof(*v));
    v->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    for (int b = 0; b < P4_VOCODER_BANDS; b++) {
        p4_svf_init(&v->mod_bp[b], v->sr);
        p4_svf_init(&v->car_bp[b], v->sr);
    }
    p4_vocoder_set(v, 4.0f, 35.0f, 5.5f, 3.5f);
}

void p4_vocoder_set(p4_vocoder_t *v, float attack_ms, float release_ms, float q, float gain)
{
    if (!v) return;
    v->atk_coef = expf(-1.0f / (0.001f * fmaxf(0.5f, attack_ms) * v->sr));
    v->rel_coef = expf(-1.0f / (0.001f * fmaxf(5.0f, release_ms) * v->sr));
    v->gain = fmaxf(0.5f, fminf(gain, 10.0f));
    float qq = fmaxf(1.5f, fminf(q, 14.0f));

    /* Log-spaced vocal formant center frequencies from 120 Hz .. 7200 Hz */
    for (int b = 0; b < P4_VOCODER_BANDS; b++) {
        float t = (float)b / (float)(P4_VOCODER_BANDS - 1);
        float fc = 120.0f * powf(60.0f, t);
        p4_svf_set(&v->mod_bp[b], fc, qq);
        p4_svf_set(&v->car_bp[b], fc, qq);
    }
}

void p4_vocoder_process_block(p4_vocoder_t *v,
                              const float *modulator,
                              const float *carrier,
                              float *out,
                              size_t n)
{
    if (!v || !modulator || !carrier || !out) return;
    for (size_t i = 0; i < n; i++) {
        float m = modulator[i];
        float c = carrier[i];
        float acc = 0.0f;
        for (int b = 0; b < P4_VOCODER_BANDS; b++) {
            float mb = fabsf(p4_svf_process(&v->mod_bp[b], m, P4_SVF_BP));
            float coef = (mb > v->env[b]) ? v->atk_coef : v->rel_coef;
            v->env[b] = mb + coef * (v->env[b] - mb);
            if (v->env[b] < 1e-18f) v->env[b] = 0.0f;
            float cb = p4_svf_process(&v->car_bp[b], c, P4_SVF_BP);
            acc += cb * v->env[b];
        }
        out[i] = tanhf(acc * v->gain);
    }
}

/* ============================================================================
 * 64-Band ESP-DSP PIE Radix-2 FFT Spectrum Analyzer
 * ============================================================================ */
static bool s_fft_inited = false;

void p4_spectrum_init(p4_spectrum_t *s)
{
    memset(s, 0, sizeof(*s));
    if (!s_fft_inited) {
        dsps_fft2r_init_fc32(NULL, P4_SPEC_FFT_N);
        s_fft_inited = true;
    }
    dsps_wind_hann_f32(s->window, P4_SPEC_FFT_N);
}

void p4_spectrum_push_block(p4_spectrum_t *s, const float *mono_in, size_t n)
{
    if (!s || !mono_in) return;
    for (size_t i = 0; i < n; i++) {
        s->ring[s->wr] = mono_in[i];
        s->wr = (s->wr + 1u) & (P4_SPEC_FFT_N - 1u);
    }
    s->ready = true;
}

void p4_spectrum_compute(p4_spectrum_t *s)
{
    if (!s || !s->ready) return;
    s->ready = false;

    uint32_t idx = s->wr;
    for (int i = 0; i < P4_SPEC_FFT_N; i++) {
        s->fft_buf[i * 2]     = s->ring[idx] * s->window[i];
        s->fft_buf[i * 2 + 1] = 0.0f;
        idx = (idx + 1u) & (P4_SPEC_FFT_N - 1u);
    }

    dsps_fft2r_fc32(s->fft_buf, P4_SPEC_FFT_N);
    dsps_bit_rev_fc32(s->fft_buf, P4_SPEC_FFT_N);

    /* Group 128 positive bins into 64 smoothed visual bars (dB-scaled) */
    for (int b = 0; b < P4_SPEC_BINS; b++) {
        int k0 = b * 2;
        int k1 = k0 + 1;
        float m0 = sqrtf(s->fft_buf[k0 * 2] * s->fft_buf[k0 * 2] + s->fft_buf[k0 * 2 + 1] * s->fft_buf[k0 * 2 + 1]);
        float m1 = sqrtf(s->fft_buf[k1 * 2] * s->fft_buf[k1 * 2] + s->fft_buf[k1 * 2 + 1] * s->fft_buf[k1 * 2 + 1]);
        float mag = (m0 + m1) * (1.0f / (float)P4_SPEC_FFT_N);
        float db = 20.0f * log10f(mag + 1e-5f);
        float norm = (db + 60.0f) / 55.0f;
        if (norm < 0.0f) norm = 0.0f;
        if (norm > 1.0f) norm = 1.0f;
        s->bins[b] = s->bins[b] * 0.65f + norm * 0.35f;
    }
}

void p4_spectrum_draw(const p4_spectrum_t *s, int x, int y, int w, int h,
                      uint16_t bar_color, uint16_t bg_color)
{
    if (!s || w < P4_SPEC_BINS || h < 8) return;
    p4_gfx_fill_rect(x, y, w, h, bg_color);
    int bw = w / P4_SPEC_BINS;
    if (bw < 2) bw = 2;
    for (int b = 0; b < P4_SPEC_BINS; b++) {
        int bx = x + b * bw;
        if (bx + bw > x + w) break;
        int bh = (int)(s->bins[b] * (float)(h - 2));
        if (bh > 0) {
            p4_gfx_fill_rect(bx, y + h - 1 - bh, bw - 1, bh, bar_color);
        }
    }
}
