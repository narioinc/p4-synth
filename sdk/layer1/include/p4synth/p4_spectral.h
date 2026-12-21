#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_fx.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. 16-Band Real-Time Channel Vocoder (Modulator = Line-In/Mic, Carrier = Synth)
 * ============================================================================ */
#define P4_VOCODER_BANDS 16

typedef struct {
    float sr;
    p4_cytomic_svf_t mod_bp[P4_VOCODER_BANDS];
    p4_cytomic_svf_t car_bp[P4_VOCODER_BANDS];
    float            env[P4_VOCODER_BANDS];
    float            atk_coef;
    float            rel_coef;
    float            gain;
} p4_vocoder_t;

void p4_vocoder_init(p4_vocoder_t *v, float sample_rate);
void p4_vocoder_set(p4_vocoder_t *v, float attack_ms, float release_ms, float q, float gain);
void p4_vocoder_process_block(p4_vocoder_t *v,
                              const float *modulator,
                              const float *carrier,
                              float *out,
                              size_t n);

/* ============================================================================
 * 2. Real-Time ESP-DSP PIE Radix-2 FFT Spectrum Analyzer (64 Visual Bins)
 * ============================================================================ */
#define P4_SPEC_FFT_N    256
#define P4_SPEC_BINS     64

typedef struct {
    float    ring[P4_SPEC_FFT_N];
    uint32_t wr;
    float    fft_buf[P4_SPEC_FFT_N * 2]; /* Complex interleaved [re, im] */
    float    window[P4_SPEC_FFT_N];
    float    bins[P4_SPEC_BINS];         /* Smoothed 0..1 normalized spectrum */
    bool     ready;
} p4_spectrum_t;

void p4_spectrum_init(p4_spectrum_t *s);
void p4_spectrum_push_block(p4_spectrum_t *s, const float *mono_in, size_t n);
void p4_spectrum_compute(p4_spectrum_t *s);
void p4_spectrum_draw(const p4_spectrum_t *s, int x, int y, int w, int h,
                      uint16_t bar_color, uint16_t bg_color);

#ifdef __cplusplus
}
#endif
