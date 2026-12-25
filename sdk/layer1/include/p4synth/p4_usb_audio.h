#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_usb_audio.h
 * @brief USB Audio Class (UAC) Digital Stereo Audio Streaming Bridge.
 *
 * Provides a lock-free stereo PCM ring buffer and UAC 1.0/2.0 sample-packing
 * layer (48 kHz, 16-bit or 24-bit stereo) so the ESP32-P4 can stream noiseless
 * digital audio to/from a host DAW/laptop/iPad over USB-HS when running in
 * USB Device mode (or act as a clean digital loopback/recorder tap when USB-OTG
 * is occupied by USB-MIDI Host).
 */

typedef enum {
    P4_UAC_FMT_S16_LE = 0,   /*!< 16-bit signed little-endian stereo (4 bytes/frame, UAC 1.0) */
    P4_UAC_FMT_S24_3LE,      /*!< 24-bit packed little-endian stereo (6 bytes/frame, UAC 2.0) */
} p4_uac_format_t;

typedef struct {
    uint32_t        sample_rate;  /*!< Nominal sample rate (default 48000 Hz) */
    p4_uac_format_t format;       /*!< PCM wire format */
    uint32_t        ring_frames;  /*!< Lock-free ring buffer capacity in stereo frames (power of 2, e.g. 2048) */
    bool            enable_rx;    /*!< Also allocate host->synth stereo return ring buffer */
} p4_uac_config_t;

typedef struct {
    uint32_t tx_frames_pushed;    /*!< Synth->Host frames queued */
    uint32_t tx_frames_sent;      /*!< Synth->Host frames drained by USB ISO IN */
    uint32_t tx_overruns;         /*!< Dropped frames when host isn't draining */
    uint32_t rx_frames_received;  /*!< Host->Synth frames received */
    uint32_t rx_underruns;        /*!< Zero-filled frames when host stream stalls */
    bool     host_streaming;      /*!< True when host has opened the UAC audio interface */
} p4_uac_stats_t;

#define P4_UAC_CONFIG_DEFAULT() { \
    .sample_rate = 48000,         \
    .format      = P4_UAC_FMT_S16_LE, \
    .ring_frames = 2048,          \
    .enable_rx   = false,         \
}

/**
 * @brief Initialize the USB Audio Class ring buffers and PCM packer.
 */
esp_err_t p4_usb_audio_init(const p4_uac_config_t *cfg);

/**
 * @brief Deinitialize and free USB Audio ring buffers.
 */
void p4_usb_audio_deinit(void);

/**
 * @brief Push a rendered stereo float block from Core 1 audio loop into the UAC TX ring (lock-free, IRAM-safe).
 *
 * @param left    Left channel float samples [-1.0 .. +1.0].
 * @param right   Right channel float samples [-1.0 .. +1.0].
 * @param frames  Number of stereo frames.
 * @return Number of frames actually enqueued.
 */
uint32_t p4_usb_audio_push_tx(const float *left, const float *right, uint32_t frames);

/**
 * @brief Drain packed wire-format PCM bytes for a USB Isochronous IN packet (called by TinyUSB UAC TX ISR/task).
 *
 * @param dst_bytes   Destination USB endpoint packet buffer.
 * @param max_bytes   Requested packet length in bytes (e.g. 192 bytes = 48 frames @ 48 kHz S16 stereo).
 * @return Bytes written into dst_bytes (zero-padded on underrun).
 */
size_t p4_usb_audio_pull_tx_bytes(uint8_t *dst_bytes, size_t max_bytes);

/**
 * @brief Push incoming USB Isochronous OUT PCM bytes from host DAW into the RX ring.
 */
size_t p4_usb_audio_push_rx_bytes(const uint8_t *src_bytes, size_t len_bytes);

/**
 * @brief Pop host->synth stereo float audio block on Core 1 (zero-fills on underrun).
 */
uint32_t p4_usb_audio_pop_rx(float *left, float *right, uint32_t frames);

/**
 * @brief Mark whether the USB host currently has the UAC alternate setting active.
 */
void p4_usb_audio_set_streaming(bool active);

/**
 * @brief Query UAC streaming counters and overrun/underrun telemetry.
 */
void p4_usb_audio_get_stats(p4_uac_stats_t *out);

#ifdef __cplusplus
}
#endif
