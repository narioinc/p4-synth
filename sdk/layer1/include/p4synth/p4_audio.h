#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_audio.h
 * @brief Hard-real-time Core 1 I2S/ES8311 stereo audio engine and lock-free event bridge.
 *
 * Drives the Waveshare ESP32-P4 ES8311 codec over 32-bit I2S DMA on dedicated
 * Core 1, draining lock-free events from Core 0 with sample-accurate slicing
 * (<21 us jitter at 48 kHz), DC-blocking, smoothed gain, and soft-knee limiting.
 */

#define P4_AUDIO_MAX_BLOCK_FRAMES 128

/**
 * @brief Real-time audio telemetry published lock-free from Core 1 -> Core 0.
 */
typedef struct {
    float cpu_load_pct;     /*!< Instantaneous DSP block CPU usage (%) */
    float cpu_peak_pct;     /*!< Peak DSP block CPU usage (%) */
    float peak_l;           /*!< Peak output level left (0..1) */
    float peak_r;           /*!< Peak output level right (0..1) */
    uint32_t blocks_rendered;
    uint32_t xruns;         /*!< DMA underrun / deadline miss counter */
    uint32_t sample_rate;
    uint16_t block_frames;
} p4_audio_stats_t;

/**
 * @brief Hard-real-time audio render callback executed on ESP32-P4 Core 1.
 *
 * Rules:
 *  - Buffers `left` and `right` are 16-byte aligned in internal HP L2 SRAM (PIE SIMD ready).
 *  - Must NOT allocate heap memory, log via printf/ESP_LOG, or take blocking mutexes.
 */
typedef void (*p4_audio_render_cb_t)(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx
);

typedef struct {
    uint32_t sample_rate;         /*!< 48000 or 44100 Hz */
    uint16_t block_frames;        /*!< 32, 64, or 128 frames */
    uint8_t volume_pct;           /*!< Initial headphone volume 0..100 */
    bool enable_speaker_pa;       /*!< false = 3.5mm headphone jack only */
    bool enable_audio_in;         /*!< true = enable full-duplex ES8311 ADC I2S RX (GPIO11) */
    uint8_t mic_gain_db;          /*!< ES8311 analog MIC/Line-In PGA gain [0..42 dB] (0 = 18 dB default) */
    p4_audio_render_cb_t render_cb;
    void *user_ctx;
} p4_audio_config_t;

/** @brief Configure ES8311 codec, I2S DMA channels, and Core 1 audio callback. */
esp_err_t p4_audio_init(const p4_audio_config_t *config);
/** @brief Start the pinned Core 1 hard-real-time audio render task. */
esp_err_t p4_audio_start(void);
/** @brief Stop Core 1 audio rendering and mute I2S DMA output cleanly. */
esp_err_t p4_audio_stop(void);
/** @brief Set ES8311 hardware headphone/line output volume [0 .. 100%]. */
esp_err_t p4_audio_set_volume(uint8_t volume_pct);
/** @brief Enable or disable the onboard NS4150B speaker power amplifier (GPIO53). */
esp_err_t p4_audio_set_speaker_pa(bool enable);

/**
 * @brief Set software master output gain boost (0.25 .. 6.0, default 2.2) with
 *        smooth tanhf() soft-limiting before 32-bit I2S conversion.
 */
void  p4_audio_set_gain(float gain);
float p4_audio_get_gain(void);

/**
 * @brief Push a MIDI/control event from Core 0 into the Core 1 lock-free queue.
 *        Automatically stamps sample_offset in [0..block_frames-1] for <21 us jitter.
 */
bool p4_audio_post_event(const p4_event_t *evt);

/**
 * @brief Sub-block event-slicing helper for sample-accurate Core 1 synth render callbacks.
 *        Splits [0..num_frames) at each event's sample_offset, calling on_event() at the
 *        exact sample boundary and render_span() for each contiguous audio slice.
 */
typedef void (*p4_audio_event_fn_t)(const p4_event_t *ev, void *ctx);
typedef void (*p4_audio_span_fn_t)(float *left, float *right, size_t nframes, void *ctx);

void p4_audio_render_sliced(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    p4_audio_event_fn_t on_event,
    p4_audio_span_fn_t render_span,
    void *ctx
);

/**
 * @brief Snapshot latest real-time DSP telemetry (safe from Core 0).
 */
void p4_audio_get_stats(p4_audio_stats_t *out);

/** @brief Set ES8311 analog input PGA gain [0..42 dB in 6 dB steps] and digital ADC volume [0..100%]. */
esp_err_t p4_audio_set_input_gain(uint8_t mic_gain_db, uint8_t adc_vol_pct);

/**
 * @brief Copy the current block's live ES8311 Line-In / Mic stereo float32 audio [-1..+1]
 *        (Core 1 render_cb only; zero-fills if enable_audio_in == false).
 * @return Number of frames copied (0 if audio input is disabled).
 */
size_t p4_audio_read_in(float *left, float *right, size_t num_frames);

/**
 * @brief Access the current block's live ES8311 Line-In / Mic input buffers (Core 1 render_cb only).
 *        Valid when p4_audio_config_t.enable_audio_in == true; 16-byte aligned float32 (-1..+1).
 */
const float *p4_audio_in_left(void);
const float *p4_audio_in_right(void);

#ifdef __cplusplus
}
#endif
