#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_wavetable.h
 * @brief Morphing Wavetable Oscillator with 8-Octave Bandlimited Mipmaps & Phase Warp.
 *
 * Stores Serum/Vital-compatible 2048-sample frames in PSRAM with an optional
 * 8-octave Nyquist-bandlimited mipmap pyramid and bend/hard-sync/wavefold warps.
 */

#define P4_WT_FRAME_LEN  2048 /* Standard Serum / Vital wavetable frame size */
#define P4_WT_MIP_LEVELS 8    /* 8-octave Nyquist band-limited mipmap pyramid */

typedef enum {
    P4_WT_WARP_NONE = 0,
    P4_WT_WARP_BEND,     /* Phase bend (asymmetric duty warp) */
    P4_WT_WARP_SYNC,     /* Hard-sync harmonic sweep (PolyBLEP anti-aliased) */
    P4_WT_WARP_FOLD,     /* 2x oversampled wavefolder saturation */
} p4_wt_warp_mode_t;

typedef struct {
    float   *frames;     /* num_frames * P4_WT_FRAME_LEN floats (base mip 0) in PSRAM */
    float   *mipmaps;    /* Optional: P4_WT_MIP_LEVELS * num_frames * P4_WT_FRAME_LEN in PSRAM */
    uint16_t num_frames;
    uint8_t  num_mips;   /* 1 if no mipmaps, P4_WT_MIP_LEVELS when band-limited mipmaps built */
    bool     owns_mem;
} p4_wavetable_bank_t;

typedef struct {
    const p4_wavetable_bank_t *bank;
    float sr;
    float phase;
    float morph;         /* 0.0 .. 1.0 across bank->num_frames */
    float warp;          /* 0.0 .. 1.0 warp intensity */
    p4_wt_warp_mode_t warp_mode;
} p4_wt_osc_t;

/**
 * @brief Generate a built-in 16-frame morphing wavetable bank in PSRAM
 *        (Sine -> Warm Analog -> Supersaw -> PWM -> Formant -> Vocal -> Bell -> Metallic).
 */
bool p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank);

/**
 * @brief Load a Serum/Vital multi-frame 16-bit PCM .wav wavetable from microSD into PSRAM.
 */
bool p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path);

/** @brief Free PSRAM frame and mipmap buffers owned by bank. */
void  p4_wt_bank_free(p4_wavetable_bank_t *bank);
/** @brief Bind oscillator to bank and initialize phase state for sample_rate Hz. */
void  p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate);
/** @brief Advance oscillator by one sample at freq_hz using mipmap selection and warp. */
float p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz);

#ifdef __cplusplus
}
#endif
