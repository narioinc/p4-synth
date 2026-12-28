#include "p4synth/p4_synth_store.h"
#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <dirent.h>
#include <unistd.h>
#include <sys/stat.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_spiffs.h"
#include "esp_rom_crc.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "p4_store";

#define P4_STORE_SD_ROOT       "/sdcard/synths"
#define P4_STORE_SPIFFS_ROOT   "/spiffs"
#define P4_STORE_SPIFFS_PART   "presets"
#define P4_STORE_DEBOUNCE_US   500000LL
#define P4_STORE_SLOT_MAGIC    0x4C533450u /* "P4SL" */
#define P4_STORE_SPIFFS_MARGIN 16384u

typedef enum {
    KV_NONE = 0,
    KV_I32,
    KV_F32,
    KV_BOOL,
    KV_STR,
    KV_U8ARR,
} kv_type_t;

typedef struct {
    char      key[P4_STORE_KEY_LEN];
    kv_type_t type;
    union {
        int32_t i32;
        float   f32;
        bool    b;
        char    str[P4_STORE_STR_LEN];
        struct {
            uint8_t data[P4_STORE_ARR_MAX];
            uint8_t len;
        } arr;
    } v;
} kv_entry_t;

typedef struct __attribute__((packed)) {
    uint32_t magic;
    uint16_t schema_ver;
    uint16_t reserved;
    uint32_t payload_len;
    uint32_t crc32;
} p4_slot_hdr_t;

struct p4_store_s {
    char              synth_id[32];
    bool              using_sd;
    bool              recovered_from_bak;
    bool              dirty;
    int64_t           last_edit_us;
    uint16_t          count;
    kv_entry_t       *entries; /* PSRAM-allocated P4_STORE_MAX_KEYS */
    SemaphoreHandle_t lock;
};

static bool s_spiffs_mounted = false;
static p4_store_handle_t s_active_handles[4] = {0};
static bool s_flush_task_started = false;

static void sanitize_id(const char *in, char *out, size_t max_len)
{
    size_t j = 0;
    for (size_t i = 0; in && in[i] && j + 1 < max_len; i++) {
        char c = in[i];
        if (isalnum((unsigned char)c) || c == '-' || c == '_') {
            out[j++] = (char)tolower((unsigned char)c);
        }
    }
    if (j == 0) strncpy(out, "default", max_len - 1);
    else out[j] = '\0';
}

static bool ensure_spiffs_mounted(void)
{
    if (s_spiffs_mounted) return true;
    esp_vfs_spiffs_conf_t conf = {
        .base_path = P4_STORE_SPIFFS_ROOT,
        .partition_label = P4_STORE_SPIFFS_PART,
        .max_files = 8,
        .format_if_mount_failed = true,
    };
    esp_err_t err = esp_vfs_spiffs_register(&conf);
    if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
        s_spiffs_mounted = true;
        return true;
    }
    ESP_LOGW(TAG, "SPIFFS mount failed (%s)", esp_err_to_name(err));
    return false;
}

static void ensure_dir(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        mkdir(path, 0775);
    }
}

/* ---- Automatic Oldest-File LRU Pruning for Internal SPIFFS Partition ---- */
typedef struct {
    char   path[96];
    time_t mtime;
    size_t size;
    bool   is_bak;
} spiffs_file_t;

static int cmp_spiffs_oldest(const void *a, const void *b)
{
    const spiffs_file_t *fa = (const spiffs_file_t *)a;
    const spiffs_file_t *fb = (const spiffs_file_t *)b;
    /* Evict .bak files first, then oldest mtime */
    if (fa->is_bak != fb->is_bak) return fa->is_bak ? -1 : 1;
    if (fa->mtime < fb->mtime) return -1;
    if (fa->mtime > fb->mtime) return 1;
    return 0;
}

esp_err_t p4_store_spiffs_prune(size_t min_free_bytes, const char *protect_synth_id)
{
    if (!ensure_spiffs_mounted()) return ESP_ERR_INVALID_STATE;

    size_t total = 0, used = 0;
    if (esp_spiffs_info(P4_STORE_SPIFFS_PART, &total, &used) != ESP_OK) return ESP_FAIL;
    if (total > used && (total - used) >= min_free_bytes) return ESP_OK;

    DIR *d = opendir(P4_STORE_SPIFFS_ROOT);
    if (!d) return ESP_FAIL;

    spiffs_file_t *files = (spiffs_file_t *)heap_caps_calloc(64, sizeof(spiffs_file_t),
                                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!files) {
        closedir(d);
        return ESP_ERR_NO_MEM;
    }

    char prot_prefix[40] = {0};
    if (protect_synth_id && protect_synth_id[0]) {
        snprintf(prot_prefix, sizeof(prot_prefix), "%.31s_", protect_synth_id);
    }

    size_t n = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && n < 64) {
        if (ent->d_name[0] == '.') continue;
        if (prot_prefix[0] && strncmp(ent->d_name, prot_prefix, strlen(prot_prefix)) == 0 &&
            !strstr(ent->d_name, ".bak")) {
            continue; /* Never evict active synth's primary files */
        }
        snprintf(files[n].path, sizeof(files[n].path), "%s/%.64s", P4_STORE_SPIFFS_ROOT, ent->d_name);
        struct stat st = {0};
        if (stat(files[n].path, &st) == 0 && S_ISREG(st.st_mode)) {
            files[n].mtime = st.st_mtime;
            files[n].size  = (size_t)st.st_size;
            files[n].is_bak = (strstr(ent->d_name, ".bak") != NULL);
            n++;
        }
    }
    closedir(d);

    qsort(files, n, sizeof(spiffs_file_t), cmp_spiffs_oldest);

    for (size_t i = 0; i < n; i++) {
        if (esp_spiffs_info(P4_STORE_SPIFFS_PART, &total, &used) == ESP_OK &&
            total > used && (total - used) >= min_free_bytes) {
            break;
        }
        if (unlink(files[i].path) == 0) {
            ESP_LOGW(TAG, "SPIFFS low space -> evicted old file '%s' (%u B)",
                     files[i].path, (unsigned)files[i].size);
        }
    }
    free(files);
    return ESP_OK;
}

/* ---- Atomic File Write (.tmp -> fsync -> .bak -> rename) ---- */
static esp_err_t atomic_write_file(const char *path, const void *data, size_t len,
                                   bool is_spiffs, const char *protect_id)
{
    if (is_spiffs) {
        p4_store_spiffs_prune(len + P4_STORE_SPIFFS_MARGIN, protect_id);
    }

    char tmp_path[144], bak_path[144];
    snprintf(tmp_path, sizeof(tmp_path), "%.136s.tmp", path);
    snprintf(bak_path, sizeof(bak_path), "%.136s.bak", path);

    FILE *f = fopen(tmp_path, "wb");
    if (!f) return ESP_FAIL;
    size_t wr = fwrite(data, 1, len, f);
    fflush(f);
    fsync(fileno(f));
    fclose(f);

    if (wr != len) {
        unlink(tmp_path);
        return ESP_FAIL;
    }

    /* Rotate existing live file -> .bak */
    struct stat st;
    if (stat(path, &st) == 0) {
        unlink(bak_path);
        rename(path, bak_path);
    }
    if (rename(tmp_path, path) != 0) {
        unlink(tmp_path);
        return ESP_FAIL;
    }
    return ESP_OK;
}

static void settings_path(p4_store_handle_t h, char *out, size_t max_len)
{
    if (h->using_sd) {
        snprintf(out, max_len, "%s/%s/settings.json", P4_STORE_SD_ROOT, h->synth_id);
    } else {
        snprintf(out, max_len, "%s/%s_settings.json", P4_STORE_SPIFFS_ROOT, h->synth_id);
    }
}

static void slot_path(p4_store_handle_t h, const char *slot_name, char *out, size_t max_len)
{
    char clean[P4_STORE_SLOT_NAME_LEN];
    sanitize_id(slot_name, clean, sizeof(clean));
    if (h->using_sd) {
        snprintf(out, max_len, "%s/%s/slots/%s.p4s", P4_STORE_SD_ROOT, h->synth_id, clean);
    } else {
        snprintf(out, max_len, "%s/%s_%s.p4s", P4_STORE_SPIFFS_ROOT, h->synth_id, clean);
    }
}

/* ---- Compact JSON Serializer & Parser for settings.json (with CRC32) ---- */
static size_t serialize_kv_json(p4_store_handle_t h, char *buf, size_t max_len)
{
    /* Build inner kv object first so we can compute exact CRC32 over it */
    char *kv = (char *)heap_caps_malloc(8192, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!kv) return 0;

    int kp = snprintf(kv, 8192, "{");
    for (uint16_t i = 0; i < h->count && kp < 8000; i++) {
        const kv_entry_t *e = &h->entries[i];
        if (e->type == KV_NONE) continue;
        if (kp > 1) kp += snprintf(kv + kp, 8192 - (size_t)kp, ",");
        kp += snprintf(kv + kp, 8192 - (size_t)kp, "\"%s\":", e->key);
        switch (e->type) {
            case KV_I32:
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "%ld", (long)e->v.i32);
                break;
            case KV_F32:
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "%.5g", (double)e->v.f32);
                break;
            case KV_BOOL:
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "%s", e->v.b ? "true" : "false");
                break;
            case KV_STR:
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "\"%s\"", e->v.str);
                break;
            case KV_U8ARR:
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "[");
                for (uint8_t k = 0; k < e->v.arr.len && kp < 8100; k++) {
                    kp += snprintf(kv + kp, 8192 - (size_t)kp, "%s%u", k ? "," : "", (unsigned)e->v.arr.data[k]);
                }
                kp += snprintf(kv + kp, 8192 - (size_t)kp, "]");
                break;
            default: break;
        }
    }
    kp += snprintf(kv + kp, 8192 - (size_t)kp, "}");

    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)kv, (uint32_t)kp);
    int total = snprintf(buf, max_len,
                         "{\"synth\":\"%s\",\"schema\":1,\"crc32\":\"%08lX\",\"kv\":%s}\n",
                         h->synth_id, (unsigned long)crc, kv);
    free(kv);
    return (total > 0 && (size_t)total < max_len) ? (size_t)total : 0;
}

static bool parse_settings_file(p4_store_handle_t h, const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 16 || sz > 12288) {
        fclose(f);
        return false;
    }

    char *buf = (char *)heap_caps_malloc((size_t)sz + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { fclose(f); return false; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    const char *crc_tag = strstr(buf, "\"crc32\":\"");
    const char *kv_tag  = strstr(buf, "\"kv\":{");
    if (!crc_tag || !kv_tag) { free(buf); return false; }

    uint32_t expected_crc = (uint32_t)strtoul(crc_tag + 9, NULL, 16);
    const char *kv_start = kv_tag + 5;
    const char *kv_end = strrchr(kv_start, '}');
    if (!kv_end || kv_end <= kv_start) { free(buf); return false; }
    /* Strip outer closing '}' of wrapper object */
    const char *inner_end = kv_end;
    while (inner_end > kv_start && *(inner_end - 1) != '}') inner_end--;
    if (inner_end <= kv_start) inner_end = kv_end;
    size_t kv_len = (size_t)(inner_end - kv_start);
    uint32_t actual_crc = esp_rom_crc32_le(0, (const uint8_t *)kv_start, (uint32_t)kv_len);
    if (actual_crc != expected_crc) {
        ESP_LOGW(TAG, "CRC mismatch in '%s' (got %08lX, want %08lX)",
                 path, (unsigned long)actual_crc, (unsigned long)expected_crc);
        free(buf);
        return false;
    }

    h->count = 0;
    const char *p = kv_start + 1;
    while (p < inner_end - 1 && h->count < P4_STORE_MAX_KEYS) {
        while (p < inner_end && (*p == ' ' || *p == ',' || *p == '\n' || *p == '\r')) p++;
        if (*p != '"') break;
        p++;
        kv_entry_t *e = &h->entries[h->count];
        memset(e, 0, sizeof(*e));
        size_t ki = 0;
        while (p < inner_end && *p != '"' && ki + 1 < P4_STORE_KEY_LEN) e->key[ki++] = *p++;
        while (p < inner_end && *p != ':') p++;
        if (*p == ':') p++;
        while (p < inner_end && *p == ' ') p++;

        if (*p == '"') {
            p++;
            e->type = KV_STR;
            size_t si = 0;
            while (p < inner_end && *p != '"' && si + 1 < P4_STORE_STR_LEN) e->v.str[si++] = *p++;
            if (*p == '"') p++;
        } else if (*p == '[') {
            p++;
            e->type = KV_U8ARR;
            while (p < inner_end && *p != ']' && e->v.arr.len < P4_STORE_ARR_MAX) {
                while (p < inner_end && (*p == ' ' || *p == ',')) p++;
                if (*p == ']') break;
                char *np = NULL;
                long val = strtol(p, &np, 10);
                if (np == p) break;
                e->v.arr.data[e->v.arr.len++] = (uint8_t)(val < 0 ? 0 : (val > 255 ? 255 : val));
                p = np;
            }
            if (*p == ']') p++;
        } else if (strncmp(p, "true", 4) == 0) {
            e->type = KV_BOOL; e->v.b = true; p += 4;
        } else if (strncmp(p, "false", 5) == 0) {
            e->type = KV_BOOL; e->v.b = false; p += 5;
        } else {
            char *np = NULL;
            const char *scan = p;
            bool is_flt = false;
            while (scan < inner_end && *scan != ',' && *scan != '}') {
                if (*scan == '.' || *scan == 'e' || *scan == 'E') is_flt = true;
                scan++;
            }
            if (is_flt) {
                e->type = KV_F32;
                e->v.f32 = strtof(p, &np);
            } else {
                e->type = KV_I32;
                e->v.i32 = (int32_t)strtol(p, &np, 10);
            }
            p = (np && np > p) ? np : scan;
        }
        h->count++;
    }

    free(buf);
    return true;
}

static void p4_store_flush_task(void *arg)
{
    (void)arg;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(150));
        int64_t now = esp_timer_get_time();
        for (int i = 0; i < 4; i++) {
            p4_store_handle_t h = s_active_handles[i];
            if (h && h->dirty && (now - h->last_edit_us) >= P4_STORE_DEBOUNCE_US) {
                p4_store_commit(h);
            }
        }
    }
}

esp_err_t p4_store_open(const char *synth_id, p4_store_handle_t *out_handle)
{
    if (!synth_id || !out_handle) return ESP_ERR_INVALID_ARG;

    p4_store_handle_t h = (p4_store_handle_t)calloc(1, sizeof(struct p4_store_s));
    if (!h) return ESP_ERR_NO_MEM;
    h->entries = (kv_entry_t *)heap_caps_calloc(P4_STORE_MAX_KEYS, sizeof(kv_entry_t),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!h->entries) { free(h); return ESP_ERR_NO_MEM; }
    h->lock = xSemaphoreCreateMutex();
    sanitize_id(synth_id, h->synth_id, sizeof(h->synth_id));

    p4_sd_status_t sdst = {0};
    p4_sd_get_status(&sdst);
    h->using_sd = sdst.mounted;

    if (h->using_sd) {
        ensure_dir(P4_STORE_SD_ROOT);
        char dir[96];
        snprintf(dir, sizeof(dir), "%s/%s", P4_STORE_SD_ROOT, h->synth_id);
        ensure_dir(dir);
        snprintf(dir, sizeof(dir), "%s/%s/slots", P4_STORE_SD_ROOT, h->synth_id);
        ensure_dir(dir);
    } else {
        ensure_spiffs_mounted();
    }

    char path[128], bak[136];
    settings_path(h, path, sizeof(path));
    snprintf(bak, sizeof(bak), "%.127s.bak", path);

    if (!parse_settings_file(h, path)) {
        if (parse_settings_file(h, bak)) {
            h->recovered_from_bak = true;
            ESP_LOGW(TAG, "Synth '%s': recovered settings from .bak!", h->synth_id);
        }
    }

    for (int i = 0; i < 4; i++) {
        if (!s_active_handles[i]) { s_active_handles[i] = h; break; }
    }
    if (!s_flush_task_started) {
        s_flush_task_started = true;
        xTaskCreatePinnedToCore(p4_store_flush_task, "p4_store_wb", 4096, NULL, 1, NULL, 0);
    }

    ESP_LOGI(TAG, "Opened store '%s' (%s, %u keys loaded)",
             h->synth_id, h->using_sd ? "microSD" : "SPIFFS-fallback", (unsigned)h->count);
    *out_handle = h;
    return ESP_OK;
}

esp_err_t p4_store_commit(p4_store_handle_t h)
{
    if (!h) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    char *buf = (char *)heap_caps_malloc(10240, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    size_t len = serialize_kv_json(h, buf, 10240);
    h->dirty = false;
    xSemaphoreGive(h->lock);

    if (len == 0) { free(buf); return ESP_FAIL; }
    char path[128];
    settings_path(h, path, sizeof(path));
    esp_err_t err = atomic_write_file(path, buf, len, !h->using_sd, h->synth_id);
    free(buf);
    return err;
}

esp_err_t p4_store_factory_reset(p4_store_handle_t h)
{
    if (!h) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    h->count = 0;
    h->dirty = false;
    xSemaphoreGive(h->lock);
    char path[128], bak[136];
    settings_path(h, path, sizeof(path));
    snprintf(bak, sizeof(bak), "%.127s.bak", path);
    unlink(path);
    unlink(bak);
    return ESP_OK;
}

void p4_store_get_stats(p4_store_handle_t h, p4_store_stats_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (h) {
        out->using_sd = h->using_sd;
        out->recovered_from_bak = h->recovered_from_bak;
        out->key_count = h->count;
    }
    if (s_spiffs_mounted) {
        size_t tot = 0, used = 0;
        if (esp_spiffs_info(P4_STORE_SPIFFS_PART, &tot, &used) == ESP_OK) {
            out->spiffs_total_bytes = (uint32_t)tot;
            out->spiffs_free_bytes  = (tot > used) ? (uint32_t)(tot - used) : 0;
        }
    }
}

/* ---- KV Helpers ---- */
static kv_entry_t *find_or_add(p4_store_handle_t h, const char *key, bool create)
{
    for (uint16_t i = 0; i < h->count; i++) {
        if (strcmp(h->entries[i].key, key) == 0) return &h->entries[i];
    }
    if (!create || h->count >= P4_STORE_MAX_KEYS) return NULL;
    kv_entry_t *e = &h->entries[h->count++];
    memset(e, 0, sizeof(*e));
    snprintf(e->key, P4_STORE_KEY_LEN, "%s", key);
    return e;
}

static void mark_dirty(p4_store_handle_t h)
{
    h->dirty = true;
    h->last_edit_us = esp_timer_get_time();
}

esp_err_t p4_store_set_i32(p4_store_handle_t h, const char *key, int32_t val)
{
    if (!h || !key) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, true);
    if (!e) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    e->type = KV_I32; e->v.i32 = val; mark_dirty(h);
    xSemaphoreGive(h->lock);
    return ESP_OK;
}

int32_t p4_store_get_i32(p4_store_handle_t h, const char *key, int32_t def)
{
    if (!h || !key) return def;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, false);
    int32_t r = (e && e->type == KV_I32) ? e->v.i32 : (e && e->type == KV_F32 ? (int32_t)e->v.f32 : def);
    xSemaphoreGive(h->lock);
    return r;
}

esp_err_t p4_store_set_f32(p4_store_handle_t h, const char *key, float val)
{
    if (!h || !key) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, true);
    if (!e) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    e->type = KV_F32; e->v.f32 = val; mark_dirty(h);
    xSemaphoreGive(h->lock);
    return ESP_OK;
}

float p4_store_get_f32(p4_store_handle_t h, const char *key, float def)
{
    if (!h || !key) return def;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, false);
    float r = (e && e->type == KV_F32) ? e->v.f32 : (e && e->type == KV_I32 ? (float)e->v.i32 : def);
    xSemaphoreGive(h->lock);
    return r;
}

esp_err_t p4_store_set_bool(p4_store_handle_t h, const char *key, bool val)
{
    if (!h || !key) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, true);
    if (!e) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    e->type = KV_BOOL; e->v.b = val; mark_dirty(h);
    xSemaphoreGive(h->lock);
    return ESP_OK;
}

bool p4_store_get_bool(p4_store_handle_t h, const char *key, bool def)
{
    if (!h || !key) return def;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, false);
    bool r = (e && e->type == KV_BOOL) ? e->v.b : def;
    xSemaphoreGive(h->lock);
    return r;
}

esp_err_t p4_store_set_str(p4_store_handle_t h, const char *key, const char *val)
{
    if (!h || !key || !val) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, true);
    if (!e) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    e->type = KV_STR;
    snprintf(e->v.str, P4_STORE_STR_LEN, "%s", val);
    mark_dirty(h);
    xSemaphoreGive(h->lock);
    return ESP_OK;
}

bool p4_store_get_str(p4_store_handle_t h, const char *key, char *out, size_t max_len, const char *def)
{
    if (!out || max_len == 0) return false;
    if (!h || !key) { snprintf(out, max_len, "%s", def ? def : ""); return false; }
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, false);
    bool found = (e && e->type == KV_STR);
    snprintf(out, max_len, "%s", found ? e->v.str : (def ? def : ""));
    xSemaphoreGive(h->lock);
    return found;
}

esp_err_t p4_store_set_u8_array(p4_store_handle_t h, const char *key, const uint8_t *arr, size_t len)
{
    if (!h || !key || !arr || len > P4_STORE_ARR_MAX) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, true);
    if (!e) { xSemaphoreGive(h->lock); return ESP_ERR_NO_MEM; }
    e->type = KV_U8ARR;
    memcpy(e->v.arr.data, arr, len);
    e->v.arr.len = (uint8_t)len;
    mark_dirty(h);
    xSemaphoreGive(h->lock);
    return ESP_OK;
}

size_t p4_store_get_u8_array(p4_store_handle_t h, const char *key, uint8_t *out, size_t max_len)
{
    if (!h || !key || !out || max_len == 0) return 0;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    kv_entry_t *e = find_or_add(h, key, false);
    size_t n = 0;
    if (e && e->type == KV_U8ARR) {
        n = e->v.arr.len < max_len ? e->v.arr.len : max_len;
        memcpy(out, e->v.arr.data, n);
    }
    xSemaphoreGive(h->lock);
    return n;
}

bool p4_store_has_key(p4_store_handle_t h, const char *key)
{
    if (!h || !key) return false;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    bool ok = (find_or_add(h, key, false) != NULL);
    xSemaphoreGive(h->lock);
    return ok;
}

esp_err_t p4_store_erase_key(p4_store_handle_t h, const char *key)
{
    if (!h || !key) return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(h->lock, portMAX_DELAY);
    for (uint16_t i = 0; i < h->count; i++) {
        if (strcmp(h->entries[i].key, key) == 0) {
            h->entries[i] = h->entries[h->count - 1];
            h->count--;
            mark_dirty(h);
            xSemaphoreGive(h->lock);
            return ESP_OK;
        }
    }
    xSemaphoreGive(h->lock);
    return ESP_ERR_NOT_FOUND;
}

/* ---- Versioned Binary/Structured Slots (.p4s) ---- */
esp_err_t p4_store_slot_save(p4_store_handle_t h, const char *slot_name, uint16_t schema_ver,
                             const void *payload, size_t len)
{
    if (!h || !slot_name || !payload || len == 0 || len > 65536) return ESP_ERR_INVALID_ARG;

    size_t total = sizeof(p4_slot_hdr_t) + len;
    uint8_t *buf = (uint8_t *)heap_caps_malloc(total, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!buf) return ESP_ERR_NO_MEM;

    p4_slot_hdr_t hdr = {
        .magic       = P4_STORE_SLOT_MAGIC,
        .schema_ver  = schema_ver,
        .reserved    = 0,
        .payload_len = (uint32_t)len,
        .crc32       = esp_rom_crc32_le(0, (const uint8_t *)payload, (uint32_t)len),
    };
    memcpy(buf, &hdr, sizeof(hdr));
    memcpy(buf + sizeof(hdr), payload, len);

    char path[128];
    slot_path(h, slot_name, path, sizeof(path));
    esp_err_t err = atomic_write_file(path, buf, total, !h->using_sd, h->synth_id);
    free(buf);
    return err;
}

static esp_err_t read_slot_file(const char *path, uint16_t expected_ver,
                                void *out_payload, size_t max_len, size_t *out_len)
{
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    p4_slot_hdr_t hdr;
    if (fread(&hdr, 1, sizeof(hdr), f) != sizeof(hdr) || hdr.magic != P4_STORE_SLOT_MAGIC) {
        fclose(f); return ESP_ERR_INVALID_CRC;
    }
    if (expected_ver != 0 && hdr.schema_ver != expected_ver) {
        fclose(f); return ESP_ERR_INVALID_VERSION;
    }
    if (hdr.payload_len > max_len) {
        fclose(f); return ESP_ERR_NO_MEM;
    }
    size_t rd = fread(out_payload, 1, hdr.payload_len, f);
    fclose(f);
    if (rd != hdr.payload_len) return ESP_ERR_INVALID_SIZE;
    uint32_t crc = esp_rom_crc32_le(0, (const uint8_t *)out_payload, hdr.payload_len);
    if (crc != hdr.crc32) return ESP_ERR_INVALID_CRC;
    if (out_len) *out_len = hdr.payload_len;
    return ESP_OK;
}

esp_err_t p4_store_slot_load(p4_store_handle_t h, const char *slot_name, uint16_t expected_ver,
                             void *out_payload, size_t max_len, size_t *out_len)
{
    if (!h || !slot_name || !out_payload || max_len == 0) return ESP_ERR_INVALID_ARG;
    char path[128], bak[136];
    slot_path(h, slot_name, path, sizeof(path));
    esp_err_t err = read_slot_file(path, expected_ver, out_payload, max_len, out_len);
    if (err == ESP_OK) return ESP_OK;

    snprintf(bak, sizeof(bak), "%.127s.bak", path);
    if (read_slot_file(bak, expected_ver, out_payload, max_len, out_len) == ESP_OK) {
        ESP_LOGW(TAG, "Recovered slot '%s' from .bak", slot_name);
        return ESP_OK;
    }
    return err;
}

size_t p4_store_slot_list(p4_store_handle_t h, p4_store_slot_info_t *out, size_t max_out)
{
    if (!h || !out || max_out == 0) return 0;
    char dir_path[112];
    if (h->using_sd) snprintf(dir_path, sizeof(dir_path), "%s/%s/slots", P4_STORE_SD_ROOT, h->synth_id);
    else snprintf(dir_path, sizeof(dir_path), "%s", P4_STORE_SPIFFS_ROOT);

    DIR *d = opendir(dir_path);
    if (!d) return 0;

    char spiffs_prefix[40];
    snprintf(spiffs_prefix, sizeof(spiffs_prefix), "%s_", h->synth_id);
    size_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < max_out) {
        size_t nl = strlen(ent->d_name);
        if (nl < 5 || strcmp(ent->d_name + nl - 4, ".p4s") != 0) continue;
        const char *base = ent->d_name;
        if (!h->using_sd) {
            if (strncmp(base, spiffs_prefix, strlen(spiffs_prefix)) != 0) continue;
            base += strlen(spiffs_prefix);
        }
        char full[192];
        snprintf(full, sizeof(full), "%s/%.64s", dir_path, ent->d_name);
        FILE *f = fopen(full, "rb");
        if (!f) continue;
        p4_slot_hdr_t hdr;
        bool ok = (fread(&hdr, 1, sizeof(hdr), f) == sizeof(hdr) && hdr.magic == P4_STORE_SLOT_MAGIC);
        fclose(f);
        if (!ok) continue;

        size_t blen = strlen(base) - 4;
        if (blen >= P4_STORE_SLOT_NAME_LEN) blen = P4_STORE_SLOT_NAME_LEN - 1;
        memcpy(out[count].name, base, blen);
        out[count].name[blen] = '\0';
        out[count].schema_ver = hdr.schema_ver;
        out[count].payload_bytes = hdr.payload_len;
        count++;
    }
    closedir(d);
    return count;
}

esp_err_t p4_store_slot_delete(p4_store_handle_t h, const char *slot_name)
{
    if (!h || !slot_name) return ESP_ERR_INVALID_ARG;
    char path[128], bak[136];
    slot_path(h, slot_name, path, sizeof(path));
    snprintf(bak, sizeof(bak), "%.127s.bak", path);
    unlink(bak);
    return (unlink(path) == 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}
