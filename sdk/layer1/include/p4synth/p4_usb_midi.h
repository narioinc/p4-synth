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
 * @file p4_usb_midi.h
 * @brief Class-Compliant USB-MIDI 1.0 Host Stack (up to 4 Simultaneous Devices via Hub).
 *
 * Enumerates USB-MIDI controllers on the ESP32-P4 USB-HS port, forwards decoded
 * notes/CCs lock-free into Core 1 p4_audio, and provides Bulk OUT TX helpers.
 */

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

/** @brief Start the USB-MIDI 1.0 Host daemon and client tasks on Core 0. */
esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config);
/** @brief Snapshot connected USB-MIDI device metadata and packet counters. */
void p4_usb_midi_get_status(p4_usb_midi_status_t *out);

/**
 * @brief Send a raw 4-byte USB-MIDI 1.0 Event Packet to the connected controller's Bulk OUT EP.
 */
esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4]);
/** @brief Send MIDI Note On (ch [0..15], note [0..127], vel [0..127]) over USB-MIDI OUT (Cable 0). */
esp_err_t p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel);
/** @brief Send MIDI Note On on a specific USB-MIDI virtual cable (cable [0..15], e.g. Cable 2 = MIDIOUT3). */
esp_err_t p4_usb_midi_send_note_on_cable(uint8_t cable, uint8_t ch, uint8_t note, uint8_t vel);
/** @brief Send MIDI Note Off (ch [0..15], note [0..127], vel [0..127]) over USB-MIDI OUT. */
esp_err_t p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel);
/** @brief Send MIDI Control Change (ch [0..15], cc [0..127], value [0..127]) over USB-MIDI OUT. */
esp_err_t p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t value);
/** @brief Send 1-byte MIDI System Realtime byte (0xF8 Clock, 0xFA Start, 0xFC Stop). */
esp_err_t p4_usb_midi_send_realtime(uint8_t status_byte);
/** @brief Fragment and transmit a MIDI SysEx buffer (including 0xF0..0xF7) over USB-MIDI OUT. */
esp_err_t p4_usb_midi_send_sysex(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif
