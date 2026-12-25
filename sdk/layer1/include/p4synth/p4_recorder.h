#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_recorder.h
 * @brief Standalone Lock-Free 16-Bit Stereo WAV Direct-to-SD Audio Recorder.
 *
 * Uses a 256 KB PSRAM ring buffer so Core 1 pushes stereo audio with zero disk
 * stalls while Core 0 drains PCM chunks and finalizes the RIFF/WAVE header.
 */

/**
 * @brief Initialize the Direct-to-SD Stereo 16-bit WAV Recorder (allocates 256 KB PSRAM ring buffer).
 */
esp_err_t p4_recorder_init(uint32_t sample_rate);

/**
 * @brief Start recording a new WAV file on microSD (e.g. "/sdcard/recordings/take_001.wav").
 *        Pass NULL to auto-number inside /sdcard/recordings/.
 */
esp_err_t p4_recorder_start(const char *path_or_null);

/**
 * @brief Stop recording, flush remaining PSRAM audio, and finalize the RIFF/WAVE header.
 */
esp_err_t p4_recorder_stop(void);

/**
 * @brief Returns true while actively recording to microSD.
 */
bool      p4_recorder_is_recording(void);

/**
 * @brief Push stereo float32 audio block from Core 1 render_cb (100% lock-free, zero disk I/O).
 */
void      p4_recorder_push_block(const float *left, const float *right, size_t n);

/**
 * @brief Drain buffered PSRAM audio to the open SD card WAV file (call periodically on Core 0).
 */
void      p4_recorder_service(void);

/**
 * @brief Return total recorded duration in seconds for the current/last take.
 */
float     p4_recorder_elapsed_sec(void);

#ifdef __cplusplus
}
#endif
