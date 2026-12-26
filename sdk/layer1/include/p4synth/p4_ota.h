#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_ota.h
 * @brief Mandatory Multi-Slot Wireless OTA Firmware Manager (ota_0 .. ota_2).
 *
 * Enumerates installed synth firmware slots in 16 MB SPI Flash, switches active
 * boot slots, and receives streamed wireless OTA images over the C6 SDIO link.
 */

#define P4_OTA_MAX_SLOTS 3

typedef struct {
    uint8_t  index;         /*!< Slot index 0..2 (ota_0..ota_2) */
    bool     valid;         /*!< True if slot contains a valid ESP32-P4 app image */
    bool     running;       /*!< True if this slot is currently executing */
    char     label[16];     /*!< Partition label ("ota_0", "ota_1", "ota_2") */
    char     app_name[36];  /*!< ESP app project_name (e.g. "p4_synth_base", "p4_port_skiff") */
    char     version[36];   /*!< App version string */
    uint32_t size_bytes;    /*!< Partition capacity in bytes */
} p4_ota_slot_info_t;

/**
 * @brief Mandatory, non-revocable OTA runtime initialization (invoked automatically
 *        by p4synth_init() in every Layer 1 & Layer 2 firmware).
 *        Logs installed OTA slots and marks the running image valid to confirm boot.
 */
esp_err_t p4_ota_init(void);

/**
 * @brief Enumerate all OTA synth firmware slots in 16 MB SPI Flash.
 * @return Number of OTA partitions found (up to P4_OTA_MAX_SLOTS).
 */
size_t p4_ota_list_slots(p4_ota_slot_info_t *out_slots, size_t max_slots);

/**
 * @brief Serialize all OTA slots into compact JSON for the Web UI Launcher.
 */
size_t p4_ota_serialize_slots_json(char *out_buf, size_t out_size);

/**
 * @brief Set the next boot partition to slot_idx (0..2) and reboot ESP32-P4 cleanly.
 */
esp_err_t p4_ota_switch_slot(uint8_t slot_idx);

/**
 * @brief Perform a clean software reset of ESP32-P4 (blanks & resets physical display
 *        first to prevent MIPI-DSI blue screen, then calls esp_restart()).
 */
void p4_ota_reboot(void);

/**
 * @brief Streaming wireless OTA API (called by p4_sdio_link when receiving P4 .bin over SDIO).
 */
esp_err_t p4_ota_begin(uint8_t slot_idx, uint32_t total_size);
esp_err_t p4_ota_write(const void *data, size_t len);
esp_err_t p4_ota_end(bool set_boot_and_reboot);
void      p4_ota_abort(void);
bool      p4_ota_is_active(void);

#ifdef __cplusplus
}
#endif
