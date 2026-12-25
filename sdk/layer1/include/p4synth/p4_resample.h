#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_resample.h
 * @brief Internal Bus Resampler (SP-404 / Octatrack Bounce-to-Sample in PSRAM).
 *
 * Captures any internal synth track or master FX bus directly into a PSRAM
 * float32 mono buffer on Core 1 (zero heap allocation, lock-free), with optional
 * threshold arming so capture starts cleanly on the first transient. Ready to
 * hand straight to p4_slicer, p4_timestretch, or p4_wav_peaks on completion.
 */

typedef enum {
    P4_RESAMP_IDLE = 0,
    P4_RESAMP_ARMED,         /*!< Waiting for audio peak > threshold to trigger capture */
    P4_RESAMP_RECORDING,     /*!< Actively capturing mono float32 frames into PSRAM */
    P4_RESAMP_DONE,          /*!< Capture finished and ready for slicing/editing */
} p4_resample_state_t;

typedef struct {
    float                       *buf;            /*!< PSRAM mono float32 capture buffer */
    uint32_t                     max_frames;     /*!< Maximum capture length in frames */
    volatile uint32_t            captured_frames;/*!< Frames recorded so far */
    float                        threshold;      /*!< Auto-arm trigger threshold (e.g. 0.03f) */
    volatile p4_resample_state_t state;
} p4_resample_t;

/**
 * @brief Allocate PSRAM internal resampling buffer for up to max_seconds at sample_rate Hz.
 */
esp_err_t p4_resample_init(p4_resample_t *r, float sample_rate, float max_seconds);

/**
 * @brief Free PSRAM capture buffer.
 */
void p4_resample_free(p4_resample_t *r);

/**
 * @brief Start capturing immediately (threshold <= 0) or arm on audio threshold (> 0).
 */
void p4_resample_start(p4_resample_t *r, float threshold);

/**
 * @brief Stop capturing early and transition to P4_RESAMP_DONE.
 */
void p4_resample_stop(p4_resample_t *r);

/**
 * @brief Feed stereo float32 audio block from Core 1 audio callback (lock-free, IRAM-safe).
 */
void p4_resample_push(p4_resample_t *r, const float *left, const float *right, uint32_t frames);

/**
 * @brief Return normalized capture progress [0.0 .. 1.0].
 */
float p4_resample_progress(const p4_resample_t *r);

#ifdef __cplusplus
}
#endif
