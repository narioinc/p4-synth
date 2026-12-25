#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_net_midi.h
 * @brief Wireless Network Music Protocols: OSC 1.0, BLE-MIDI 1.0 & AppleMIDI / RTP-MIDI.
 *
 * Parses UDP/BLE datagrams bridged from the onboard ESP32-C6 radio into
 * p4_controls updates and Core 1 lock-free MIDI audio events.
 */

/**
 * @brief Callback invoked when a wireless OSC message arrives (e.g. "/p4/bpm" or custom paths).
 */
typedef void (*p4_osc_cb_t)(const char *address, float value, void *user_ctx);

/**
 * @brief Register an optional callback for custom OSC addresses beyond built-in
 *        "/p4/ctrl/<id>" and "/p4/note/<n>".
 */
void p4_net_midi_set_osc_cb(p4_osc_cb_t cb, void *user_ctx);

/**
 * @brief Parse and dispatch an Open Sound Control (OSC 1.0) UDP datagram received from
 *        ESP32-C6 Wi-Fi 6 (supports float 'f' and int32 'i' arguments):
 *          - "/p4/ctrl/<id>"  -> p4_ctrl_set_value(id, val, P4_CTRL_SRC_WEBUI)
 *          - "/p4/note/<num>" -> p4_audio_post_event(NOTE_ON if val>0 else NOTE_OFF)
 * @return true if valid OSC packet was parsed and dispatched.
 */
bool p4_net_midi_parse_osc(const uint8_t *pkt, size_t len);

/**
 * @brief Parse and dispatch a standard Bluetooth LE MIDI 1.0 packet (header + timestamp + MIDI)
 *        received from ESP32-C6 BLE 5.3 into Core 1 p4_audio_post_event().
 * @return Number of MIDI messages decoded.
 */
size_t p4_net_midi_parse_ble(const uint8_t *pkt, size_t len);

/**
 * @brief Parse and dispatch a standard AppleMIDI / RTP-MIDI payload (RFC 6295 MIDI command section).
 * @return Number of MIDI messages decoded.
 */
size_t p4_net_midi_parse_rtp(const uint8_t *pkt, size_t len);

#ifdef __cplusplus
}
#endif
