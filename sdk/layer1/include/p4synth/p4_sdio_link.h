#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sdio_link.h
 * @brief 40 MHz 4-Bit SDIO Host Bridge between ESP32-P4 and Onboard ESP32-C6 Radio.
 *
 * Multiplexes WebUI control/key telemetry, Virtual Display dirty-band frames,
 * wireless OSC/RTP-MIDI packets, Wi-Fi provisioning, and 64 KB PSRAM-buffered OTA.
 */

/**
 * @brief Start the 4-bit SDIO Host link to the onboard ESP32-C6 (Core 0).
 *        Automatically registers the Virtual Display sink and bridges Web UI
 *        controls & keys into Core 1's lock-free audio event queue.
 */
esp_err_t p4_sdio_link_start(void);

/**
 * @brief Returns true when the 4-bit SDIO link to the ESP32-C6 is online.
 */
bool p4_sdio_link_is_online(void);

/**
 * @brief Provision ESP32-C6 Wi-Fi credentials directly over 4-bit SDIO.
 */
bool p4_sdio_link_set_wifi(const char *ssid, const char *pass);

/**
 * @brief Mirror a control value change from P4 hardware / USB-MIDI to the Web UI.
 */
bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value);

/**
 * @brief Optional hook for incoming Web UI piano/pad key events (used by Layer 2 FM-1).
 */
typedef void (*p4_sdio_key_cb_t)(bool note_on, uint8_t channel, uint8_t note, float velocity, void *ctx);
void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx);

#ifdef __cplusplus
}
#endif
