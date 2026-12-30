#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_usb_audio_host.h
 * @brief USB Audio Class (UAC 1.0 & UAC 2.0) Host Capture Driver for ESP32-P4.
 *
 * Streams live 48 kHz dry instrument/guitar audio from class-compliant USB audio
 * interfaces (e.g. NUX Mighty Plug Pro, Behringer UMC, Focusrite, iRig HD) over
 * the ESP32-P4 USB-OTG Host port into a lock-free stereo float32 ring buffer with
 * PI-controlled drift-compensating Hermite resampling for click-free Core 1 DSP.
 */

typedef struct {
    uint32_t sample_rate;        /*!< Desired sample rate (default 48000 Hz) */
    uint16_t target_fill_frames; /*!< Target jitter ring fill in stereo frames (default 192 = 4 ms) */
    bool     force_full_speed;   /*!< false = native HS 480 Mbps (required for UAC 2.0 e.g. NUX MP-3) */
    bool     install_usb_host;   /*!< true = call usb_host_install() if not already installed */
} p4_usb_audio_host_config_t;

#define P4_USB_AUDIO_HOST_CONFIG_DEFAULT() { \
    .sample_rate        = 48000,             \
    .target_fill_frames = 192,               \
    .force_full_speed   = false,             \
    .install_usb_host   = true,              \
}

typedef struct {
    bool     connected;
    bool     streaming;
    uint16_t vid;
    uint16_t pid;
    uint8_t  uac_version;        /*!< 1 = UAC 1.0, 2 = UAC 2.0 */
    uint8_t  channels;           /*!< 1 (mono) or 2 (stereo) */
    uint8_t  subslot_bytes;      /*!< 2 (S16), 3 (S24_3LE), or 4 (S32_LE) */
    uint8_t  bit_depth;          /*!< 16, 24, or 32 */
    uint16_t ep_mps;             /*!< ISO IN endpoint wMaxPacketSize */
    uint32_t rx_packets;         /*!< Completed ISO IN packets */
    uint32_t rx_frames;          /*!< Total stereo frames unpacked */
    uint32_t overruns;           /*!< Ring buffer overrun frames */
    uint32_t underruns;          /*!< Ring buffer underrun frames */
    uint32_t ring_fill;          /*!< Current ring buffer fill (stereo frames) */
    float    peak_l;             /*!< Peak left input amplitude [0..1] (decays per query) */
    float    peak_r;             /*!< Peak right input amplitude [0..1] (decays per query) */
    int32_t  raw_peak_i32;       /*!< Diagnostic max abs raw integer sample */
    char     product_name[64];
} p4_usb_audio_host_status_t;

/**
 * @brief Start the USB Audio Host capture driver (Core 0 USB tasks + lock-free ring).
 */
esp_err_t p4_usb_audio_host_start(const p4_usb_audio_host_config_t *cfg);

/**
 * @brief Query live USB Audio Host connection, format, and streaming telemetry.
 */
void p4_usb_audio_host_get_status(p4_usb_audio_host_status_t *out);

/**
 * @brief Read drift-compensated stereo float32 audio [-1..+1] on Core 1 (hard-RT, lock-free).
 *        Zero-fills if no USB audio device is streaming.
 *
 * @return Number of frames populated (always num_frames; 0 if not streaming).
 */
size_t p4_usb_audio_host_read(float *left, float *right, size_t num_frames);

#ifdef __cplusplus
}
#endif
