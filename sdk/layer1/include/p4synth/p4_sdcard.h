#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sdcard.h
 * @brief microSD Card Mount (4-Bit SDMMC), PSRAM WAV Scanner, Binary Blobs & Direct Tape Recorder.
 *
 * Non-fatally mounts FAT32 microSD on SDMMC Slot 0 and provides PSRAM sample
 * loading, binary project slot persistence, and lock-free stereo WAV capture.
 */

#define P4_SD_MOUNT_POINT "/sdcard"
#define P4_SD_MAX_SAMPLES 16
#define P4_SD_MAX_NAME    32

/**
 * @brief Loaded PCM WAV sample stored in 32 MB PSRAM as normalized float32 (-1..+1).
 */
typedef struct {
    char     name[P4_SD_MAX_NAME];
    float   *pcm;          /* Mono float32 samples in PSRAM */
    uint32_t num_frames;
    uint32_t sample_rate;
    bool     loaded;
} p4_wav_sample_t;

typedef struct {
    bool     mounted;
    uint32_t total_mb;
    uint32_t free_mb;
    uint16_t sample_count;
    uint16_t drum_count;
    bool     tape_recording;
    uint32_t tape_seconds;
    uint32_t tape_bytes_written;
    char     tape_filename[48];
} p4_sd_status_t;

/**
 * @brief Mount onboard microSD card on Waveshare ESP32-P4-WIFI6-DEV-KIT SDMMC Slot 0
 *        (D0..D3=GPIO39..42, CLK=GPIO43, CMD=GPIO44, on-chip LDO4).
 *        Non-fatal if no SD card is inserted: returns ESP_ERR_NOT_FOUND and synth
 *        continues running cleanly with built-in wavetables and RAM fallback.
 */
esp_err_t p4_sd_init(void);

/**
 * @brief Query current SD card & Tape Recorder status (thread-safe).
 */
void p4_sd_get_status(p4_sd_status_t *out);

/**
 * @brief Scan a directory (e.g. "/sdcard/samples") and load up to `max_out` 16-bit PCM WAV
 *        files into 32 MB PSRAM. Returns number of WAV files loaded.
 */
int p4_sd_scan_wav_dir(const char *dir_path, p4_wav_sample_t *out_arr, int max_out, size_t max_bytes_per_file);

/**
 * @brief Save / load binary project or preset blobs to /sdcard/projects/<name>.
 */
esp_err_t p4_sd_save_blob(const char *rel_path, const void *data, size_t len);
esp_err_t p4_sd_load_blob(const char *rel_path, void *data, size_t max_len, size_t *out_len);

/**
 * @brief Start / stop lossless 48 kHz 16-bit Stereo WAV Direct-to-SD Tape Recording.
 *        Core 1 audio callback calls p4_sd_tape_push() (lock-free into PSRAM ring buffer);
 *        a low-priority Core 0 task flushes 16 KB chunks to /sdcard/recordings/jam_XXX.wav.
 */
esp_err_t p4_sd_tape_start(uint32_t sample_rate);
esp_err_t p4_sd_tape_stop(void);
bool      p4_sd_tape_is_recording(void);

/**
 * @brief Lock-free audio-thread push (Core 1 safe, never blocks or allocates).
 */
void p4_sd_tape_push(const float *left, const float *right, size_t num_frames);

#ifdef __cplusplus
}
#endif
