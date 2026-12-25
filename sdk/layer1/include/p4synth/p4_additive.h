#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_additive.h
 * @brief 32-Partial Additive / Harmonic Resynthesis & Formant Bank Engine.
 *
 * Synthesizes up to 32 phase-coherent sine partials with automatic Nyquist
 * rolloff (zero aliasing), spectral tilt, odd/even harmonic morphing, bell-like
 * inharmonicity stretch, comb/notch harmonic sculpting, and a 3-band parallel
 * formant filter for vocal/choir/brass timbres.
 */

#define P4_ADDITIVE_MAX_PARTIALS 32

typedef enum {
    P4_VOWEL_NONE = 0,       /*!< Flat spectral response (no formant shaping) */
    P4_VOWEL_A,              /*!< /a/ ("ah") — F1=730 Hz, F2=1090 Hz, F3=2440 Hz */
    P4_VOWEL_E,              /*!< /e/ ("eh") — F1=530 Hz, F2=1840 Hz, F3=2480 Hz */
    P4_VOWEL_I,              /*!< /i/ ("ee") — F1=270 Hz, F2=2290 Hz, F3=3010 Hz */
    P4_VOWEL_O,              /*!< /o/ ("oh") — F1=570 Hz, F2=840 Hz,  F3=2410 Hz */
    P4_VOWEL_U,              /*!< /u/ ("oo") — F1=300 Hz, F2=870 Hz,  F3=2240 Hz */
} p4_vowel_t;

typedef struct {
    uint8_t    num_partials; /*!< Active partial count [1 .. 32] */
    float      tilt;         /*!< Spectral brightness tilt [-1.0 = dark 1/n^2, 0.0 = saw 1/n, +1.0 = bright] */
    float      odd_even;     /*!< Harmonic parity balance [-1.0 = odd/square only, 0.0 = all, +1.0 = even only] */
    float      inharmonicity;/*!< Stiff-string/bell stretch factor B [0.0 .. 0.08]: f_n = n*f0*sqrt(1 + B*n^2) */
    float      comb_depth;   /*!< Harmonic comb-filter modulation depth [0.0 .. 1.0] */
    float      comb_freq;    /*!< Harmonic comb periodicity in partial-index cycles [0.5 .. 8.0] */
    float      formant_mix;  /*!< Blend of vocal formant shaping [0.0 .. 1.0] */
    float      formant_shift;/*!< Formant frequency multiplier [0.5 .. 2.0] (gender/throat scaling) */
    p4_vowel_t vowel;        /*!< Target vowel formant profile */
} p4_additive_params_t;

typedef struct {
    float                sample_rate;
    float                freq_hz;
    uint32_t             phase[P4_ADDITIVE_MAX_PARTIALS];
    uint32_t             inc[P4_ADDITIVE_MAX_PARTIALS];
    float                amp[P4_ADDITIVE_MAX_PARTIALS];
    float                custom_amp[P4_ADDITIVE_MAX_PARTIALS]; /*!< Optional user-drawn partial weights */
    bool                 use_custom_amps;
    p4_additive_params_t params;
} p4_additive_t;

/**
 * @brief Initialize additive synthesizer voice with default saw-like harmonic spectrum.
 */
void p4_additive_init(p4_additive_t *a, float sample_rate);

/**
 * @brief Update spectral sculpting parameters and recompute partial gains/frequencies.
 */
void p4_additive_set_params(p4_additive_t *a, const p4_additive_params_t *params);

/**
 * @brief Set fundamental pitch in Hz and update Nyquist-bandlimited partial increments.
 */
void p4_additive_set_freq(p4_additive_t *a, float freq_hz);

/**
 * @brief Supply custom per-partial amplitude weights (e.g., from an FFT analysis or touch bar graph).
 *
 * @param a       Additive engine instance.
 * @param weights Array of length count (values [0.0 .. 1.0]). Pass NULL to return to parametric spectrum.
 * @param count   Number of partial weights (clamped to P4_ADDITIVE_MAX_PARTIALS).
 */
void p4_additive_set_custom_partials(p4_additive_t *a, const float *weights, uint8_t count);

/**
 * @brief Reset all partial phases to zero (phase-locked note-on attack).
 */
void p4_additive_reset_phase(p4_additive_t *a);

/**
 * @brief Render one mono audio block (replaces out buffer contents).
 */
void p4_additive_render(p4_additive_t *a, float *out, uint32_t frames);

#ifdef __cplusplus
}
#endif
