#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_fx.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_spectral.h
 * @brief 16-Band Channel Vocoder and ESP-DSP PIE Radix-2 FFT Spectrum Analyzer.
 *
 * Uses 4-lane SoA bandpass filter banks for voice/instrument vocoding on Core 1
 * and a 256-point Hann-windowed FFT producing 64 smoothed visual bins on Core 0.
 */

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

/** @brief Initialize 16 log-spaced bandpass vocoder bands for sample_rate Hz. */
void p4_vocoder_init(p4_vocoder_t *v, float sample_rate);
/** @brief Configure envelope follower attack/release (ms), bandpass Q, and makeup gain. */
void p4_vocoder_set(p4_vocoder_t *v, float attack_ms, float release_ms, float q, float gain);
/** @brief Imprint modulator spectral envelope onto carrier and write n samples to out. */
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

/** @brief Initialize 256-point Hann window and FFT state. */
void p4_spectrum_init(p4_spectrum_t *s);
/** @brief Push n mono audio samples from Core 1 into the spectrum ring buffer. */
void p4_spectrum_push_block(p4_spectrum_t *s, const float *mono_in, size_t n);
/** @brief Run Radix-2 FFT on Core 0 and update smoothed bins[0..63] in [0..1]. */
void p4_spectrum_compute(p4_spectrum_t *s);
/** @brief Render spectrum bars directly onto the Layer 1 RGB565 framebuffer. */
void p4_spectrum_draw(const p4_spectrum_t *s, int x, int y, int w, int h,
                      uint16_t bar_color, uint16_t bg_color);

#ifdef __cplusplus
}
#endif
