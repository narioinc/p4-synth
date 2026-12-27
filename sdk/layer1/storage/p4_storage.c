#include "p4synth/p4_storage.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>
#include "esp_log.h"
#include "esp_attr.h"

static const char *TAG = "p4_storage";

static void ensure_dir(const char *path)
{
    struct stat st;
    if (stat(path, &st) != 0) {
        mkdir(path, 0755);
    }
}

static void build_preset_path(char *out, size_t out_len, const char *bank, const char *name)
{
    const char *b = (bank && bank[0]) ? bank : "default";
    ensure_dir(P4_SD_MOUNT_POINT "/presets");
    char dir[96];
    snprintf(dir, sizeof(dir), P4_SD_MOUNT_POINT "/presets/%.24s", b);
    ensure_dir(dir);
    snprintf(out, out_len, "%s/%.31s.json", dir, name);
}

esp_err_t p4_preset_save(const char *bank, const char *name)
{
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) return ESP_ERR_INVALID_STATE;

    /* Enumerate all registered control IDs from the Layer 1 JSON schema (staged in PSRAM) */
    static EXT_RAM_BSS_ATTR char schema_buf[4096];
    size_t slen = p4_controls_serialize_schema(schema_buf, sizeof(schema_buf));
    if (slen == 0) return ESP_FAIL;

    static EXT_RAM_BSS_ATTR char out_json[3072];
    int pos = snprintf(out_json, sizeof(out_json), "{\"name\":\"%.31s\",\"params\":{", name);
    int written_params = 0;

    const char *p = schema_buf;
    while ((p = strstr(p, "\"id\":")) != NULL && pos < (int)sizeof(out_json) - 40) {
        p += 5;
        char *end = NULL;
        long id_val = strtol(p, &end, 10);
        if (end && end != p && id_val >= 0 && id_val <= 65535) {
            uint16_t id = (uint16_t)id_val;
            float v = p4_ctrl_get_value(id);
            pos += snprintf(out_json + pos, sizeof(out_json) - (size_t)pos,
                            "%s\"%u\":%.4f", written_params > 0 ? "," : "", (unsigned)id, v);
            written_params++;
            p = end;
        }
    }
    pos += snprintf(out_json + pos, sizeof(out_json) - (size_t)pos, "}}");

    char path[144];
    build_preset_path(path, sizeof(path), bank, name);
    FILE *f = fopen(path, "wb");
    if (!f) return ESP_FAIL;
    size_t nw = fwrite(out_json, 1, (size_t)pos, f);
    fclose(f);
    if (nw != (size_t)pos) return ESP_FAIL;

    ESP_LOGI(TAG, "Saved JSON preset '%s' (%d params, %d bytes)", path, written_params, pos);
    return ESP_OK;
}

esp_err_t p4_preset_load(const char *bank, const char *name)
{
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;

    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) return ESP_ERR_INVALID_STATE;

    char path[144];
    build_preset_path(path, sizeof(path), bank, name);
    FILE *f = fopen(path, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;

    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0 || sz > 16384) {
        fclose(f);
        return ESP_ERR_INVALID_SIZE;
    }

    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(f); return ESP_ERR_NO_MEM; }
    size_t rd = fread(buf, 1, (size_t)sz, f);
    fclose(f);
    buf[rd] = '\0';

    const char *p = strstr(buf, "\"params\"");
    int applied = 0;
    if (p) {
        p = strchr(p, '{');
        if (p) p++;
        while (p && *p && *p != '}') {
            const char *q1 = strchr(p, '"');
            if (!q1) break;
            const char *q2 = strchr(q1 + 1, '"');
            if (!q2) break;
            const char *colon = strchr(q2 + 1, ':');
            if (!colon) break;
            uint16_t id = (uint16_t)atoi(q1 + 1);
            char *end = NULL;
            float val = strtof(colon + 1, &end);
            if (end && end != colon + 1) {
                p4_ctrl_set_value(id, val, P4_CTRL_SRC_HARDWARE);
                applied++;
                p = end;
            } else {
                break;
            }
        }
    }
    free(buf);
    ESP_LOGI(TAG, "Loaded JSON preset '%s' (%d params applied)", path, applied);
    return ESP_OK;
}

size_t p4_preset_list(const char *bank, p4_preset_entry_t *out_list, size_t max_entries)
{
    if (!out_list || max_entries == 0) return 0;
    p4_sd_status_t st;
    p4_sd_get_status(&st);
    if (!st.mounted) return 0;

    const char *b = (bank && bank[0]) ? bank : "default";
    char dir_path[96];
    snprintf(dir_path, sizeof(dir_path), P4_SD_MOUNT_POINT "/presets/%.24s", b);
    DIR *d = opendir(dir_path);
    if (!d) return 0;

    size_t count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < max_entries) {
        size_t nl = strlen(ent->d_name);
        if (nl <= 5 || strcmp(ent->d_name + nl - 5, ".json") != 0) continue;

        p4_preset_entry_t *e = &out_list[count++];
        memset(e, 0, sizeof(*e));
        size_t base_len = nl - 5;
        if (base_len >= P4_PRESET_MAX_NAME) base_len = P4_PRESET_MAX_NAME - 1;
        memcpy(e->name, ent->d_name, base_len);

        char full[160];
        snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        struct stat fst;
        if (stat(full, &fst) == 0) e->size_bytes = (uint32_t)fst.st_size;
    }
    closedir(d);
    return count;
}

esp_err_t p4_preset_delete(const char *bank, const char *name)
{
    if (!name || !name[0]) return ESP_ERR_INVALID_ARG;
    char path[144];
    build_preset_path(path, sizeof(path), bank, name);
    return (unlink(path) == 0) ? ESP_OK : ESP_ERR_NOT_FOUND;
}
