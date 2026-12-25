#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_storage.h
 * @brief Banked JSON Control-Surface Preset Manager on microSD (/sdcard/presets/).
 *
 * Snapshots and restores all registered p4_controls parameter values as
 * human-readable JSON files organized by bank name.
 */

#define P4_PRESET_MAX_NAME 32
#define P4_PRESET_MAX_LIST 32

typedef struct {
    char     name[P4_PRESET_MAX_NAME];
    uint32_t size_bytes;
} p4_preset_entry_t;

/**
 * @brief Save all currently registered Layer 1 control values (p4_controls) into a
 *        human-readable JSON preset file at /sdcard/presets/<bank>/<name>.json.
 *
 *        Parameters are stored as {"synth":"...","name":"...","params":{"<id>":<val>,...}}.
 */
esp_err_t p4_preset_save(const char *bank, const char *name);

/**
 * @brief Load a JSON preset from /sdcard/presets/<bank>/<name>.json and apply every
 *        stored control value via p4_ctrl_set_value(..., P4_CTRL_SRC_INTERNAL).
 */
esp_err_t p4_preset_load(const char *bank, const char *name);

/**
 * @brief List available JSON preset names in /sdcard/presets/<bank>/.
 * @return Number of preset entries written to out_list (0..max_entries).
 */
size_t p4_preset_list(const char *bank, p4_preset_entry_t *out_list, size_t max_entries);

/**
 * @brief Delete a preset file at /sdcard/presets/<bank>/<name>.json.
 */
esp_err_t p4_preset_delete(const char *bank, const char *name);

#ifdef __cplusplus
}
#endif
