#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_patch_io.h
 * @brief Portable JSON Patch & Multi-Track Project Serializer (.p4patch / .p4proj).
 *
 * Serializes and deserializes synth patches and multi-track projects (metadata,
 * tempo/swing, named parameter key-value pairs) to/from human-readable JSON
 * buffers or SD card files. Ideal for sharing presets across devices, exporting
 * projects over the WebUI, and version-controlled patch banks.
 */

#define P4_PATCH_MAX_PARAMS 64
#define P4_PATCH_NAME_LEN   32

typedef struct {
    char  key[24];
    float value;
} p4_patch_kv_t;

typedef struct {
    char          name[P4_PATCH_NAME_LEN];
    char          synth_id[24];   /*!< Target synth engine identifier (e.g., "p4-nova", "p4-studio") */
    uint16_t      version;        /*!< Schema version (default 1) */
    float         bpm;            /*!< Project tempo in BPM */
    float         swing;          /*!< Project swing [0.0 .. 1.0] */
    uint16_t      num_params;
    p4_patch_kv_t params[P4_PATCH_MAX_PARAMS];
} p4_patch_doc_t;

/**
 * @brief Initialize an empty patch document with metadata.
 */
void p4_patch_doc_init(p4_patch_doc_t *doc, const char *name, const char *synth_id);

/**
 * @brief Set or append a named float parameter in the patch document.
 */
esp_err_t p4_patch_doc_set(p4_patch_doc_t *doc, const char *key, float value);

/**
 * @brief Look up a named float parameter; returns default_val if key is absent.
 */
float p4_patch_doc_get(const p4_patch_doc_t *doc, const char *key, float default_val);

/**
 * @brief Serialize a patch document into compact UTF-8 JSON (returns bytes written, or 0 on overflow).
 */
size_t p4_patch_to_json(const p4_patch_doc_t *doc, char *out_buf, size_t max_len);

/**
 * @brief Parse a JSON patch string back into a p4_patch_doc_t structure.
 */
esp_err_t p4_patch_from_json(const char *json, size_t len, p4_patch_doc_t *out_doc);

/**
 * @brief Save a patch document directly to an SD card / VFS JSON file.
 */
esp_err_t p4_patch_save_file(const p4_patch_doc_t *doc, const char *path);

/**
 * @brief Load a patch document directly from an SD card / VFS JSON file.
 */
esp_err_t p4_patch_load_file(const char *path, p4_patch_doc_t *out_doc);

#ifdef __cplusplus
}
#endif
