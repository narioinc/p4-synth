#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define P4_USB_MIDI_MAX_DEVS 4

typedef struct {
    bool connected;
    bool has_out_ep;
    uint8_t connected_count;
    uint16_t vid;
    uint16_t pid;
    char product_name[64];
    uint32_t rx_packets;
    uint32_t tx_packets;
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

/**
 * @brief Send a raw 4-byte USB-MIDI 1.0 Event Packet to the connected controller's Bulk OUT EP.
 */
esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4]);
esp_err_t p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel);
esp_err_t p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel);
esp_err_t p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t value);
esp_err_t p4_usb_midi_send_realtime(uint8_t status_byte); /* 0xF8 Clock, 0xFA Start, 0xFC Stop */
esp_err_t p4_usb_midi_send_sysex(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
