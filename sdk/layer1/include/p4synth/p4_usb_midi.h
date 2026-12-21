#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool connected;
    uint16_t vid;
    uint16_t pid;
    char product_name[64];
    uint32_t rx_packets;
} p4_usb_midi_status_t;

/**
 * @brief Optional callback invoked on Core 0 for every decoded USB-MIDI event
 *        (in addition to automatic lock-free forwarding to Core 1 audio engine).
 */
typedef void (*p4_usb_midi_event_cb_t)(const p4_event_t *evt, const uint8_t raw_packet[4], void *user_ctx);

typedef struct {
    bool forward_to_audio;          /*!< true = auto-post decoded MIDI events to p4_audio_post_event() */
    p4_usb_midi_event_cb_t event_cb;
    void *user_ctx;
} p4_usb_midi_config_t;

#define P4_USB_MIDI_CONFIG_DEFAULT() { \
    .forward_to_audio = true,          \
    .event_cb = NULL,                  \
    .user_ctx = NULL,                  \
}

esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config);
void p4_usb_midi_get_status(p4_usb_midi_status_t *out);

#ifdef __cplusplus
}
#endif
