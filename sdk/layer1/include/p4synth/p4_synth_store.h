#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_synth_store.h
 * @brief Standardized Per-Synth Persistent Storage (microSD Primary + Internal SPIFFS Fallback).
 *
 * Provides every Layer 1 synth an isolated persistent namespace:
 *   - microSD mounted:   /sdcard/synths/<synth_id>/settings.json + slots/<name>.p4s
 *   - no microSD:        /spiffs/<synth_id>_settings.json + <synth_id>_<name>.p4s
 *                        (2 MB 'presets' SPIFFS partition with automatic oldest-file LRU
 *                         pruning when free space drops below needed headroom)
 *
 * Guarantees:
 *   - Crash-safe atomic writes (.tmp -> fsync -> .bak -> rename) + CRC32 integrity
 *   - Automatic .bak recovery if power is lost mid-write
 *   - 500 ms debounced Core 0 background flusher (never blocks Core 1 audio)
 *   - Forward-compatible typed KV settings (missing keys cleanly return defaults)
 */

#define P4_STORE_MAX_KEYS      64
#define P4_STORE_KEY_LEN       24
#define P4_STORE_STR_LEN       48
#define P4_STORE_ARR_MAX       32
#define P4_STORE_SLOT_NAME_LEN 32

typedef struct p4_store_s *p4_store_handle_t;

typedef struct {
    char     name[P4_STORE_SLOT_NAME_LEN];
    uint16_t schema_ver;
    uint32_t payload_bytes;
} p4_store_slot_info_t;

typedef struct {
    bool     using_sd;          /*!< true = /sdcard/synths/<id>, false = internal SPIFFS fallback */
    bool     recovered_from_bak;/*!< true if primary settings.json was corrupt and .bak was loaded */
    uint16_t key_count;
    uint32_t spiffs_total_bytes;
    uint32_t spiffs_free_bytes;
} p4_store_stats_t;

/**
 * @brief Open (or create) persistent storage for `synth_id` (e.g. "p4-mars8", "p4-patch26").
 *        Loads existing settings.json (or .bak fallback) into PSRAM cache.
 */
esp_err_t p4_store_open(const char *synth_id, p4_store_handle_t *out_handle);

/**
 * @brief Immediately flush any pending dirty settings to microSD / SPIFFS.
 */
esp_err_t p4_store_commit(p4_store_handle_t h);

/**
 * @brief Erase all synth-local KV settings (settings.json + .bak) and reset in-RAM cache.
 */
esp_err_t p4_store_factory_reset(p4_store_handle_t h);

/**
 * @brief Query storage backend status, key count, and SPIFFS headroom.
 */
void p4_store_get_stats(p4_store_handle_t h, p4_store_stats_t *out);

/**
 * @brief Evict oldest cached files in internal 'presets' SPIFFS partition until at least
 *        `min_free_bytes` are free (skipping `protect_synth_id` if non-NULL).
 *        Called automatically before SPIFFS writes when space is low.
 */
esp_err_t p4_store_spiffs_prune(size_t min_free_bytes, const char *protect_synth_id);

/* ---- Typed Key-Value Settings (500 ms debounced async auto-save on Core 0) ---- */
esp_err_t p4_store_set_i32(p4_store_handle_t h, const char *key, int32_t val);
int32_t   p4_store_get_i32(p4_store_handle_t h, const char *key, int32_t default_val);

esp_err_t p4_store_set_f32(p4_store_handle_t h, const char *key, float val);
float     p4_store_get_f32(p4_store_handle_t h, const char *key, float default_val);

esp_err_t p4_store_set_bool(p4_store_handle_t h, const char *key, bool val);
bool      p4_store_get_bool(p4_store_handle_t h, const char *key, bool default_val);

esp_err_t p4_store_set_str(p4_store_handle_t h, const char *key, const char *val);
bool      p4_store_get_str(p4_store_handle_t h, const char *key, char *out, size_t max_len, const char *def);

esp_err_t p4_store_set_u8_array(p4_store_handle_t h, const char *key, const uint8_t *arr, size_t len);
size_t    p4_store_get_u8_array(p4_store_handle_t h, const char *key, uint8_t *out, size_t max_len);

bool      p4_store_has_key(p4_store_handle_t h, const char *key);
esp_err_t p4_store_erase_key(p4_store_handle_t h, const char *key);

/* ---- Versioned Binary/Structured Preset Slots (Immediate Atomic Write + CRC32) ---- */
esp_err_t p4_store_slot_save(p4_store_handle_t h, const char *slot_name, uint16_t schema_ver,
                             const void *payload, size_t len);
esp_err_t p4_store_slot_load(p4_store_handle_t h, const char *slot_name, uint16_t expected_ver,
                             void *out_payload, size_t max_len, size_t *out_len);
size_t    p4_store_slot_list(p4_store_handle_t h, p4_store_slot_info_t *out, size_t max_out);
esp_err_t p4_store_slot_delete(p4_store_handle_t h, const char *slot_name);

#ifdef __cplusplus
}
#endif
