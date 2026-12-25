#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_granular.h
 * @brief Real-time PSRAM Granular Synthesizer & Live Cloud/Freeze Engine.
 *
 * Uses a PSRAM-resident circular stereo/mono audio buffer (typically 2-10 seconds
 * at 48 kHz) with up to P4_GRANULAR_MAX_GRAINS overlapping windowed grains.
 * Supports live audio input recording with instant freeze, independent pitch
 * transposition and playhead position, stochastic spray/jitter, reverse grain
 * probability, and equal-power stereo spread.
 */

#define P4_GRANULAR_MAX_GRAINS 16

typedef enum {
    P4_GRAIN_WIN_HANN = 0,   /*!< Raised-cosine Hann window: 0.5*(1 - cos(2*pi*u)), smooth spectral sidelobes */
    P4_GRAIN_WIN_TUKEY,      /*!< Flat-top Tukey (alpha=0.5): preserves transient energy inside grain */
    P4_GRAIN_WIN_TRIANGLE,   /*!< Bartlett triangular window: minimal CPU, constant-sum at 50% overlap */
    P4_GRAIN_WIN_EXP_DECAY,  /*!< Fast-attack exponential-decay percussive grain envelope */
} p4_grain_window_t;

typedef struct {
    float position;          /*!< Normalized readhead position in buffer [0.0 .. 1.0] (0=newest, 1=oldest) */
    float grain_ms;          /*!< Grain duration in milliseconds [5.0 .. 500.0] */
    float density_hz;        /*!< Grain spawn rate in grains/sec [1.0 .. 80.0] */
    float pitch_semitones;   /*!< Pitch transposition in semitones [-24.0 .. +24.0] */
    float pitch_jitter;      /*!< Random per-grain pitch deviation in semitones [0.0 .. 12.0] */
    float spray;             /*!< Random per-grain position scatter [0.0 .. 1.0] of buffer */
    float stereo_spread;     /*!< Random per-grain stereo pan width [0.0 .. 1.0] */
    float reverse_prob;      /*!< Probability a spawned grain plays backwards [0.0 .. 1.0] */
    float feedback;          /*!< Wet cloud feedback into live capture buffer [0.0 .. 0.85] */
    float mix;               /*!< Dry/wet blend [0.0 = dry, 1.0 = full granular cloud] */
    p4_grain_window_t window;/*!< Window shape applied to every active grain */
    bool freeze;             /*!< When true, stops writing incoming audio to freeze the current cloud */
} p4_granular_params_t;

typedef struct {
    bool     active;
    float    read_pos;       /*!< Fractional sample index inside circular buffer */
    float    read_inc;       /*!< Per-sample playback stride (signed for reverse grains) */
    float    env_phase;      /*!< Normalized envelope phase [0.0 .. 1.0] */
    float    env_inc;        /*!< 1.0f / grain_length_samples */
    float    pan_l;          /*!< Equal-power left gain */
    float    pan_r;          /*!< Equal-power right gain */
} p4_grain_voice_t;

typedef struct {
    int16_t             *buf;          /*!< PSRAM mono int16_t circular capture buffer */
    uint32_t             buf_frames;   /*!< Capacity in audio frames (power-of-two preferred) */
    uint32_t             write_pos;    /*!< Current circular write index */
    float                sample_rate;  /*!< Sample rate in Hz (e.g., 48000.0f) */
    float                spawn_accum;  /*!< Phase accumulator for grain scheduler */
    uint32_t             rng_state;    /*!< Lock-free xorshift32 PRNG state */
    float                fb_l;         /*!< Previous feedback sample */
    p4_granular_params_t params;
    p4_grain_voice_t     grains[P4_GRANULAR_MAX_GRAINS];
} p4_granular_t;

/**
 * @brief Initialize granular engine and allocate circular buffer in PSRAM (with SRAM fallback).
 *
 * @param g            Pointer to engine instance to initialize.
 * @param sample_rate  Audio sample rate in Hz (e.g. 48000.0f); sets ms-to-samples scaling.
 * @param max_seconds  Circular buffer duration in seconds (e.g. 4.0f -> 384 KB in PSRAM).
 * @return ESP_OK on success, ESP_ERR_NO_MEM if buffer allocation fails.
 */
esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds);

/**
 * @brief Release PSRAM buffer owned by the granular engine.
 */
void p4_granular_free(p4_granular_t *g);

/**
 * @brief Reset buffer contents and silence all active grains without reallocating memory.
 */
void p4_granular_reset(p4_granular_t *g);

/**
 * @brief Load an external mono int16_t sample into the granular buffer and enable freeze mode.
 *
 * @param g           Granular engine instance.
 * @param pcm         Source mono int16_t PCM samples.
 * @param num_frames  Number of frames to copy (clamped to g->buf_frames).
 */
void p4_granular_load_pcm(p4_granular_t *g, const int16_t *pcm, uint32_t num_frames);

/**
 * @brief Update granular synthesis parameters with safe clamping to prevent NaN/instability.
 */
void p4_granular_set_params(p4_granular_t *g, const p4_granular_params_t *params);

/**
 * @brief Process one stereo audio block (in-place or separate buffers) on Core 1.
 *
 * @param g       Granular engine instance.
 * @param in_l    Dry left input block (may be NULL when used as a pure frozen synth).
 * @param in_r    Dry right input block (may be NULL).
 * @param out_l   Output left block (length = frames).
 * @param out_r   Output right block (length = frames).
 * @param frames  Number of stereo frames in this audio block (e.g. 64).
 */
void p4_granular_process(p4_granular_t *g,
                         const float *in_l, const float *in_r,
                         float *out_l, float *out_r,
                         uint32_t frames);

#ifdef __cplusplus
}
#endif
