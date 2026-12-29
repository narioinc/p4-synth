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
 * @brief Immediately roll back a failing firmware to the last known working OTA slot
 *        (via esp_ota_mark_app_invalid_rollback_and_reboot() if PENDING_VERIFY, else
 *        falls back to the first valid in-flash slot ota_0..ota_2) and reboot cleanly.
 */
void p4_ota_rollback_now(const char *reason);

/**
 * @brief Streaming wireless OTA API (called by p4_sdio_link when receiving P4 .bin over SDIO).
 */
esp_err_t p4_ota_begin(uint8_t slot_idx, uint32_t total_size);
esp_err_t p4_ota_write(const void *data, size_t len);
esp_err_t p4_ota_end(bool set_boot_and_reboot);
void      p4_ota_abort(void);
bool      p4_ota_is_active(void);

/* ============================================================================
 * microSD Card Firmware Loader (Hidden 4th Flash Partition: sd_slot / ota_3)
 * ============================================================================ */

#define P4_OTA_SD_DIR      "/sdcard/firmwares"
#define P4_OTA_SD_MAX_BINS 64

typedef struct {
    char     filename[48];   /*!< Filename inside /sdcard/firmwares (e.g. "p4_mars8.bin") */
    char     app_name[36];   /*!< ESP app project_name from esp_app_desc_t */
    char     version[36];    /*!< App version string */
    uint32_t size_bytes;     /*!< File size on SD card in bytes */
    int8_t   cached_slot;    /*!< 0..2 if in ota_0..ota_2, 3 if in sd_slot (ota_3), else -1 */
    bool     running;        /*!< True if this exact SHA-256 image is currently executing */
} p4_ota_sd_entry_t;

typedef void (*p4_ota_sd_progress_cb_t)(uint32_t bytes_done, uint32_t total_bytes, void *ctx);

/**
 * @brief Returns true if the hidden 4th partition (sd_slot / ota_3) exists in flash.
 */
bool p4_ota_sd_has_hidden_slot(void);

/**
 * @brief Scan /sdcard/firmwares for .bin files (reads 288-byte ESP32-P4 header per file).
 * @return Number of valid ESP32-P4 firmware images found.
 */
size_t p4_ota_sd_list(p4_ota_sd_entry_t *out_entries, size_t max_entries);

/**
 * @brief Serialize /sdcard/firmwares .bin list into compact JSON for Web UI.
 */
size_t p4_ota_sd_serialize_json(char *out_buf, size_t out_size);

/**
 * @brief Load and boot a firmware from /sdcard/firmwares/<filename> using the
 *        dedicated hidden sd_slot (ota_3) without ejecting ota_0..ota_2.
 *        Uses SHA-256 cache-hit fast boot if already resident in flash, and
 *        automatic NVS trampoline when switching directly from sd_slot -> sd_slot.
 */
esp_err_t p4_ota_sd_boot(const char *filename, p4_ota_sd_progress_cb_t progress_cb, void *ctx);

/**
 * @brief Internal early-boot hook called by p4_ota_init() to complete a pending
 *        sd_slot -> sd_slot NVS trampoline switch before audio/UI starts.
 */
void p4_ota_sd_check_trampoline(void);

/**
 * @brief Streaming upload of a .bin firmware from WebUI -> /sdcard/firmwares/<filename>.
 *        Stages into a temp file, validates ESP32-P4 image header & size on end,
 *        then atomically renames into /sdcard/firmwares/.
 */
esp_err_t p4_ota_sd_upload_begin(const char *filename, uint32_t total_size);
esp_err_t p4_ota_sd_upload_write(const void *data, size_t len);
esp_err_t p4_ota_sd_upload_end(void);
void      p4_ota_sd_upload_abort(void);
bool      p4_ota_sd_upload_is_active(void);

/**
 * @brief Delete a firmware .bin file from /sdcard/firmwares/<filename>.
 */
esp_err_t p4_ota_sd_delete(const char *filename);

#ifdef __cplusplus
}
#endif
