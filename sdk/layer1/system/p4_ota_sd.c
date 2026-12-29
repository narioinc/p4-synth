#include "p4synth/p4_ota.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_display_sinks.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <dirent.h>
#include <sys/stat.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_app_format.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "nvs_flash.h"
#include "nvs.h"

static const char *TAG = "p4_ota_sd";

#define SD_NVS_NS       "p4_ota_sd"
#define SD_NVS_KEY_PEND "pending"
#define SD_CHUNK_BYTES  16384u

static const esp_partition_t *find_sd_slot_a(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_3,
                                    NULL);
}

static const esp_partition_t *find_sd_slot_b(void)
{
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP,
                                    ESP_PARTITION_SUBTYPE_APP_OTA_4,
                                    NULL);
}

/* Pick an inactive hidden SD slot (ping-pong between sd_slot_a and sd_slot_b for 1-reboot switching) */
static const esp_partition_t *pick_target_sd_slot(const esp_partition_t *running)
{
    const esp_partition_t *a = find_sd_slot_a();
    const esp_partition_t *b = find_sd_slot_b();
    if (!a && !b) return NULL;
    if (running && a && running->address == a->address) {
        return b ? b : a;
    }
    return a ? a : b;
}

static bool ensure_nvs_ready(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        if (nvs_flash_erase() != ESP_OK) return false;
        err = nvs_flash_init();
    }
    return (err == ESP_OK);
}

static bool is_safe_filename(const char *fn)
{
    if (!fn || fn[0] == '\0' || strlen(fn) >= 48) return false;
    if (strstr(fn, "..") || strchr(fn, '/') || strchr(fn, '\\')) return false;
    size_t len = strlen(fn);
    if (len < 5 || strcasecmp(fn + len - 4, ".bin") != 0) return false;
    return true;
}

static bool read_bin_header(const char *fullpath, esp_app_desc_t *out_desc, uint32_t *out_size)
{
    struct stat st;
    if (stat(fullpath, &st) != 0) return false;
    if (st.st_size < (off_t)(sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t))) {
        return false;
    }

    FILE *f = fopen(fullpath, "rb");
    if (!f) return false;

    uint8_t hdr_buf[sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t)];
    size_t rd = fread(hdr_buf, 1, sizeof(hdr_buf), f);
    fclose(f);
    if (rd != sizeof(hdr_buf)) return false;

    esp_image_header_t img_hdr;
    memcpy(&img_hdr, hdr_buf, sizeof(img_hdr));
    if (img_hdr.magic != ESP_IMAGE_HEADER_MAGIC) return false;
    if (img_hdr.chip_id != ESP_CHIP_ID_ESP32P4) return false;

    esp_app_desc_t desc;
    memcpy(&desc, hdr_buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (desc.magic_word != ESP_APP_DESC_MAGIC_WORD) return false;

    if (out_desc) *out_desc = desc;
    if (out_size) *out_size = (uint32_t)st.st_size;
    return true;
}

static const esp_partition_t *find_sha256_match_in_flash(const uint8_t sha256[32], int8_t *out_slot_idx)
{
    for (int i = 0; i < 5; i++) {
        esp_partition_subtype_t sub = (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + i);
        const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, sub, NULL);
        if (!p) continue;
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) == ESP_OK &&
            desc.magic_word == ESP_APP_DESC_MAGIC_WORD &&
            memcmp(desc.app_elf_sha256, sha256, 32) == 0) {
            if (out_slot_idx) *out_slot_idx = (int8_t)i;
            return p;
        }
    }
    if (out_slot_idx) *out_slot_idx = -1;
    return NULL;
}

static int cmp_sd_entry(const void *a, const void *b)
{
    const p4_ota_sd_entry_t *ea = (const p4_ota_sd_entry_t *)a;
    const p4_ota_sd_entry_t *eb = (const p4_ota_sd_entry_t *)b;
    return strcasecmp(ea->filename, eb->filename);
}

bool p4_ota_sd_has_hidden_slot(void)
{
    return (find_sd_slot_a() != NULL || find_sd_slot_b() != NULL);
}

size_t p4_ota_sd_list(p4_ota_sd_entry_t *out_entries, size_t max_entries)
{
    if (!out_entries || max_entries == 0) return 0;

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) {
        if (p4_sd_init() != ESP_OK) return 0;
    }

    DIR *dir = opendir(P4_OTA_SD_DIR);
    if (!dir) return 0;

    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *sd_slot = pick_target_sd_slot(running);
    uint32_t max_bin_size = sd_slot ? sd_slot->size : 0x1F0000u;

    size_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL && count < max_entries) {
        if (ent->d_name[0] == '.') continue;
        if (!is_safe_filename(ent->d_name)) continue;

        char fullpath[128];
        snprintf(fullpath, sizeof(fullpath), "%s/%.47s", P4_OTA_SD_DIR, ent->d_name);

        esp_app_desc_t desc;
        uint32_t fsz = 0;
        if (!read_bin_header(fullpath, &desc, &fsz)) continue;
        if (fsz > max_bin_size) continue;

        p4_ota_sd_entry_t *e = &out_entries[count++];
        memset(e, 0, sizeof(*e));
        snprintf(e->filename, sizeof(e->filename), "%.47s", ent->d_name);
        snprintf(e->app_name, sizeof(e->app_name), "%.31s", desc.project_name);
        snprintf(e->version, sizeof(e->version), "%.31s", desc.version);
        e->size_bytes = fsz;

        int8_t match_idx = -1;
        const esp_partition_t *match_part = find_sha256_match_in_flash(desc.app_elf_sha256, &match_idx);
        e->cached_slot = match_idx;
        e->running = (match_part != NULL && running != NULL && match_part->address == running->address);
    }
    closedir(dir);

    if (count > 1) {
        qsort(out_entries, count, sizeof(p4_ota_sd_entry_t), cmp_sd_entry);
    }
    return count;
}

size_t p4_ota_sd_serialize_json(char *out_buf, size_t out_size)
{
    if (!out_buf || out_size < 64) return 0;

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) {
        p4_sd_init();
        p4_sd_get_status(&st);
    }

    bool has_slot = p4_ota_sd_has_hidden_slot();
    static p4_ota_sd_entry_t items[P4_OTA_SD_MAX_BINS];
    size_t n = st.mounted ? p4_ota_sd_list(items, P4_OTA_SD_MAX_BINS) : 0;

    int pos = snprintf(out_buf, out_size,
                       "{\"mounted\":%s,\"has_sd_slot\":%s,\"dir\":\"%s\",\"firmwares\":[",
                       st.mounted ? "true" : "false",
                       has_slot ? "true" : "false",
                       P4_OTA_SD_DIR);
    for (size_t i = 0; i < n && pos < (int)out_size - 160; i++) {
        pos += snprintf(out_buf + pos, out_size - (size_t)pos,
                        "%s{\"file\":\"%s\",\"name\":\"%s\",\"ver\":\"%s\",\"size\":%lu,\"cached\":%d,\"running\":%s}",
                        (i > 0) ? "," : "",
                        items[i].filename,
                        items[i].app_name,
                        items[i].version,
                        (unsigned long)items[i].size_bytes,
                        (int)items[i].cached_slot,
                        items[i].running ? "true" : "false");
    }
    pos += snprintf(out_buf + pos, out_size - (size_t)pos, "]}");
    return (size_t)pos;
}

esp_err_t p4_ota_sd_boot(const char *filename, p4_ota_sd_progress_cb_t progress_cb, void *ctx)
{
    if (!is_safe_filename(filename)) {
        ESP_LOGE(TAG, "Invalid SD firmware filename: '%s'", filename ? filename : "(null)");
        return ESP_ERR_INVALID_ARG;
    }

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted && p4_sd_init() != ESP_OK) {
        ESP_LOGE(TAG, "microSD card not mounted");
        return ESP_ERR_NOT_FOUND;
    }

    char fullpath[128];
    snprintf(fullpath, sizeof(fullpath), "%s/%.47s", P4_OTA_SD_DIR, filename);

    esp_app_desc_t desc;
    uint32_t file_size = 0;
    if (!read_bin_header(fullpath, &desc, &file_size)) {
        ESP_LOGE(TAG, "Invalid or non-ESP32-P4 firmware: %s", fullpath);
        return ESP_ERR_INVALID_ARG;
    }

    const esp_partition_t *running = esp_ota_get_running_partition();

    /* 1. Zero-wear SHA-256 cache-hit check across ota_0..ota_2 + sd_slot */
    int8_t match_idx = -1;
    const esp_partition_t *match_part = find_sha256_match_in_flash(desc.app_elf_sha256, &match_idx);
    if (match_part) {
        if (running && match_part->address == running->address) {
            ESP_LOGI(TAG, "'%s' (%s) is already running in %s", filename, desc.project_name, running->label);
            return ESP_OK;
        }
        ESP_LOGI(TAG, "SHA-256 cache hit! '%s' already in %s — instant boot (0 flash writes)",
                 filename, match_part->label);
        esp_err_t serr = esp_ota_set_boot_partition(match_part);
        if (serr == ESP_OK) {
            p4_ota_reboot();
        }
        return serr;
    }

    /* 2. Pick an inactive hidden SD ping-pong slot (sd_slot_a / sd_slot_b) — never touch ota_0..ota_2 */
    const esp_partition_t *sd_slot = pick_target_sd_slot(running);
    if (!sd_slot) {
        ESP_LOGE(TAG, "Hidden sd_slot (ota_3/ota_4) missing from partition table! Flash updated partition table once over USB.");
        return ESP_ERR_NOT_FOUND;
    }
    if (file_size > sd_slot->size) {
        ESP_LOGE(TAG, "%s (%lu B) exceeds %s capacity (%lu B)",
                 filename, (unsigned long)file_size, sd_slot->label, (unsigned long)sd_slot->size);
        return ESP_ERR_INVALID_SIZE;
    }

    /* 3. Legacy single-slot fallback: only trampoline via ota_0 if board lacks sd_slot_b (ota_4) */
    if (running && running->address == sd_slot->address) {
        ESP_LOGI(TAG, "Currently running in sd_slot — saving NVS trampoline for '%s' and hopping via ota_0", filename);
        if (!ensure_nvs_ready()) return ESP_FAIL;
        nvs_handle_t nvs;
        esp_err_t nerr = nvs_open(SD_NVS_NS, NVS_READWRITE, &nvs);
        if (nerr != ESP_OK) return nerr;
        nerr = nvs_set_str(nvs, SD_NVS_KEY_PEND, filename);
        if (nerr == ESP_OK) nerr = nvs_commit(nvs);
        nvs_close(nvs);
        if (nerr != ESP_OK) return nerr;

        return p4_ota_switch_slot(0);
    }

    /* 4. Direct stream from microSD -> hidden sd_slot (ota_3) */
    ESP_LOGI(TAG, "Flashing SD firmware '%s' (%s, %lu bytes) -> %s...",
             filename, desc.project_name, (unsigned long)file_size, sd_slot->label);

    if (p4_sd_tape_is_recording()) {
        p4_sd_tape_stop();
        vTaskDelay(pdMS_TO_TICKS(150));
    }
    p4_audio_stop();
    /* Blank & turn off 7" DSI backlight BEFORE SPI Flash erase/write stalls PSRAM DPI DMA
     * (prevents full blue-screen flash while staging into hidden sd_slot). */
    p4_display_prepare_reboot();

    FILE *f = fopen(fullpath, "rb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to open %s", fullpath);
        return ESP_ERR_NOT_FOUND;
    }

    uint8_t *buf = (uint8_t *)heap_caps_malloc(SD_CHUNK_BYTES, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!buf) buf = (uint8_t *)malloc(SD_CHUNK_BYTES);
    if (!buf) {
        fclose(f);
        return ESP_ERR_NO_MEM;
    }

    esp_ota_handle_t ota_h = 0;
    esp_err_t err = esp_ota_begin(sd_slot, file_size, &ota_h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin(sd_slot) failed: %s", esp_err_to_name(err));
        free(buf);
        fclose(f);
        return err;
    }

    uint32_t done = 0;
    uint32_t last_cb = 0;
    if (progress_cb) progress_cb(0, file_size, ctx);

    while (done < file_size) {
        size_t want = (file_size - done) > SD_CHUNK_BYTES ? SD_CHUNK_BYTES : (size_t)(file_size - done);
        size_t rd = fread(buf, 1, want, f);
        if (rd == 0) {
            ESP_LOGE(TAG, "Unexpected EOF reading %s at %lu/%lu", filename,
                     (unsigned long)done, (unsigned long)file_size);
            err = ESP_FAIL;
            break;
        }
        err = esp_ota_write(ota_h, buf, rd);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "esp_ota_write failed at %lu: %s", (unsigned long)done, esp_err_to_name(err));
            break;
        }
        done += (uint32_t)rd;
        if (done - last_cb >= 65536u || done == file_size) {
            last_cb = done;
            if (progress_cb) progress_cb(done, file_size, ctx);
            vTaskDelay(1);
        }
    }

    free(buf);
    fclose(f);

    if (err != ESP_OK) {
        esp_ota_abort(ota_h);
        return err;
    }

    err = esp_ota_end(ota_h);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end(sd_slot) verification failed: %s", esp_err_to_name(err));
        return err;
    }

    err = esp_ota_set_boot_partition(sd_slot);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition(sd_slot) failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "SD firmware '%s' staged in %s — rebooting!", desc.project_name, sd_slot->label);
    p4_ota_reboot();
    return ESP_OK;
}

void p4_ota_sd_check_trampoline(void)
{
    if (!ensure_nvs_ready()) return;

    nvs_handle_t nvs;
    if (nvs_open(SD_NVS_NS, NVS_READWRITE, &nvs) != ESP_OK) return;

    char pending[48] = {0};
    size_t len = sizeof(pending);
    esp_err_t err = nvs_get_str(nvs, SD_NVS_KEY_PEND, pending, &len);
    if (err == ESP_OK && pending[0] != '\0') {
        /* Clear immediately BEFORE flashing so a bad binary can never cause a boot loop */
        nvs_erase_key(nvs, SD_NVS_KEY_PEND);
        nvs_commit(nvs);
        nvs_close(nvs);

        ESP_LOGI(TAG, "NVS trampoline active — completing SD firmware load for '%s'...", pending);
        esp_err_t berr = p4_ota_sd_boot(pending, NULL, NULL);
        if (berr != ESP_OK) {
            ESP_LOGE(TAG, "Trampoline SD boot of '%s' failed (%s) — staying in current slot",
                     pending, esp_err_to_name(berr));
        }
        return;
    }
    nvs_close(nvs);
}

/* ============================================================================
 * Streaming WebUI -> microSD Firmware Upload (/sdcard/firmwares/<filename>)
 *
 * Buffers the entire incoming .bin in 32 MB PSRAM during the SDIO transfer so
 * SDMMC Slot 1 (C6 SDIO) and SDMMC Slot 0 (microSD) NEVER contend mid-stream!
 * Validates the ESP32-P4 image header in RAM before writing once to microSD.
 * ============================================================================ */
#define SD_UPLOAD_TMP_PATH P4_OTA_SD_DIR "/.upload.tmp"

static uint8_t *s_up_buf = NULL;
static uint32_t s_up_cap = 0;
static char     s_up_target[48] = {0};
static uint32_t s_up_written = 0;

void p4_ota_sd_upload_abort(void)
{
    if (s_up_buf) {
        free(s_up_buf);
        s_up_buf = NULL;
    }
    s_up_cap = 0;
    s_up_target[0] = '\0';
    s_up_written = 0;
}

bool p4_ota_sd_upload_is_active(void)
{
    return (s_up_buf != NULL);
}

esp_err_t p4_ota_sd_upload_begin(const char *filename, uint32_t total_size)
{
    p4_ota_sd_upload_abort();
    if (!is_safe_filename(filename)) {
        ESP_LOGE(TAG, "SD upload rejected invalid filename: '%s'", filename ? filename : "(null)");
        return ESP_ERR_INVALID_ARG;
    }

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted && p4_sd_init() != ESP_OK) {
        ESP_LOGE(TAG, "SD upload failed: no microSD card mounted");
        return ESP_ERR_NOT_FOUND;
    }

    const esp_partition_t *sd_slot = find_sd_slot_a();
    uint32_t max_sz = sd_slot ? sd_slot->size : 0x1F0000u;
    if (total_size < 288u || total_size > max_sz) {
        ESP_LOGE(TAG, "SD upload rejected: %lu B outside valid range (288..%lu B)",
                 (unsigned long)total_size, (unsigned long)max_sz);
        return ESP_ERR_INVALID_SIZE;
    }

    s_up_buf = (uint8_t *)heap_caps_malloc(total_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_up_buf) {
        ESP_LOGE(TAG, "PSRAM alloc failed for %lu B SD upload", (unsigned long)total_size);
        return ESP_ERR_NO_MEM;
    }

    s_up_cap = total_size;
    snprintf(s_up_target, sizeof(s_up_target), "%.47s", filename);
    s_up_written = 0;
    ESP_LOGI(TAG, "SD firmware upload started -> PSRAM buffer for %s (%lu bytes)", s_up_target, (unsigned long)total_size);
    return ESP_OK;
}

esp_err_t p4_ota_sd_upload_write(const void *data, size_t len)
{
    if (!s_up_buf || !data || len == 0) return ESP_ERR_INVALID_STATE;
    if (s_up_written + (uint32_t)len > s_up_cap) {
        ESP_LOGE(TAG, "SD upload overflow (%lu + %u > %lu)",
                 (unsigned long)s_up_written, (unsigned)len, (unsigned long)s_up_cap);
        p4_ota_sd_upload_abort();
        return ESP_ERR_INVALID_SIZE;
    }
    memcpy(s_up_buf + s_up_written, data, len);
    s_up_written += (uint32_t)len;
    return ESP_OK;
}

esp_err_t p4_ota_sd_upload_end(void)
{
    if (!s_up_buf || s_up_target[0] == '\0' || s_up_written < 288u) {
        p4_ota_sd_upload_abort();
        return ESP_ERR_INVALID_STATE;
    }

    /* Validate ESP32-P4 image header directly in PSRAM before touching SD card */
    esp_image_header_t img_hdr;
    memcpy(&img_hdr, s_up_buf, sizeof(img_hdr));
    esp_app_desc_t desc;
    memcpy(&desc, s_up_buf + sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t), sizeof(desc));
    if (img_hdr.magic != ESP_IMAGE_HEADER_MAGIC ||
        img_hdr.chip_id != ESP_CHIP_ID_ESP32P4 ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        ESP_LOGE(TAG, "Uploaded file '%s' failed ESP32-P4 image header check — discarding", s_up_target);
        p4_ota_sd_upload_abort();
        return ESP_ERR_INVALID_ARG;
    }

    /* Single sequential flush from PSRAM -> /sdcard/firmwares/<filename> */
    mkdir(P4_OTA_SD_DIR, 0775);
    FILE *f = fopen(SD_UPLOAD_TMP_PATH, "wb");
    if (!f) {
        ESP_LOGE(TAG, "Failed to create %s", SD_UPLOAD_TMP_PATH);
        p4_ota_sd_upload_abort();
        return ESP_FAIL;
    }
    setvbuf(f, NULL, _IONBF, 0);

    uint8_t *io_buf = (uint8_t *)heap_caps_aligned_alloc(64, 512u, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!io_buf) {
        ESP_LOGE(TAG, "Internal 512B DMA buffer alloc failed");
        fclose(f);
        remove(SD_UPLOAD_TMP_PATH);
        p4_ota_sd_upload_abort();
        return ESP_ERR_NO_MEM;
    }
    uint32_t pos = 0;
    bool ok = true;
    while (pos < s_up_written) {
        size_t chunk = (s_up_written - pos) > 512u ? 512u : (size_t)(s_up_written - pos);
        memcpy(io_buf, s_up_buf + pos, chunk);
        if (fwrite(io_buf, 1, chunk, f) != chunk) {
            ESP_LOGE(TAG, "SD flush error at %lu / %lu bytes", (unsigned long)pos, (unsigned long)s_up_written);
            ok = false;
            break;
        }
        pos += (uint32_t)chunk;
        if ((pos & 0x7FFFu) == 0) vTaskDelay(1);
    }
    free(io_buf);
    fflush(f);
    fclose(f);

    if (!ok) {
        remove(SD_UPLOAD_TMP_PATH);
        p4_ota_sd_upload_abort();
        return ESP_FAIL;
    }

    char final_path[128];
    snprintf(final_path, sizeof(final_path), "%s/%.47s", P4_OTA_SD_DIR, s_up_target);
    remove(final_path); /* FATFS rename() fails if destination already exists */
    if (rename(SD_UPLOAD_TMP_PATH, final_path) != 0) {
        ESP_LOGE(TAG, "Failed to rename %s -> %s", SD_UPLOAD_TMP_PATH, final_path);
        remove(SD_UPLOAD_TMP_PATH);
        p4_ota_sd_upload_abort();
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "Saved SD firmware '%s' (%s, %lu bytes) to %s",
             s_up_target, desc.project_name, (unsigned long)s_up_written, final_path);
    p4_ota_sd_upload_abort();
    return ESP_OK;
}

esp_err_t p4_ota_sd_delete(const char *filename)
{
    if (!is_safe_filename(filename)) {
        ESP_LOGE(TAG, "SD delete rejected invalid filename: '%s'", filename ? filename : "(null)");
        return ESP_ERR_INVALID_ARG;
    }

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted && p4_sd_init() != ESP_OK) {
        return ESP_ERR_NOT_FOUND;
    }

    char fullpath[128];
    snprintf(fullpath, sizeof(fullpath), "%s/%.47s", P4_OTA_SD_DIR, filename);
    if (remove(fullpath) != 0) {
        ESP_LOGE(TAG, "Failed to delete %s", fullpath);
        return ESP_ERR_NOT_FOUND;
    }
    ESP_LOGI(TAG, "Deleted SD firmware: %s", fullpath);
    return ESP_OK;
}
