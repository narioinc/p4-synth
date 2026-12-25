#include "p4synth/p4_patch_io.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

void p4_patch_doc_init(p4_patch_doc_t *doc, const char *name, const char *synth_id)
{
    if (!doc) return;
    memset(doc, 0, sizeof(*doc));
    doc->version = 1;
    doc->bpm     = 120.0f;
    doc->swing   = 0.0f;
    if (name)     snprintf(doc->name, sizeof(doc->name), "%s", name);
    if (synth_id) snprintf(doc->synth_id, sizeof(doc->synth_id), "%s", synth_id);
}

esp_err_t p4_patch_doc_set(p4_patch_doc_t *doc, const char *key, float value)
{
    if (!doc || !key || !key[0]) return ESP_ERR_INVALID_ARG;
    for (uint16_t i = 0; i < doc->num_params; i++) {
        if (strcmp(doc->params[i].key, key) == 0) {
            doc->params[i].value = value;
            return ESP_OK;
        }
    }
    if (doc->num_params >= P4_PATCH_MAX_PARAMS) return ESP_ERR_NO_MEM;
    p4_patch_kv_t *kv = &doc->params[doc->num_params++];
    snprintf(kv->key, sizeof(kv->key), "%s", key);
    kv->value = value;
    return ESP_OK;
}

float p4_patch_doc_get(const p4_patch_doc_t *doc, const char *key, float default_val)
{
    if (!doc || !key) return default_val;
    for (uint16_t i = 0; i < doc->num_params; i++) {
        if (strcmp(doc->params[i].key, key) == 0) {
            return doc->params[i].value;
        }
    }
    return default_val;
}

size_t p4_patch_to_json(const p4_patch_doc_t *doc, char *out_buf, size_t max_len)
{
    if (!doc || !out_buf || max_len < 64) return 0;
    int pos = snprintf(out_buf, max_len,
                       "{\"v\":%u,\"name\":\"%s\",\"synth\":\"%s\",\"bpm\":%.2f,\"swing\":%.3f,\"params\":{",
                       (unsigned)doc->version, doc->name, doc->synth_id, doc->bpm, doc->swing);
    if (pos < 0 || (size_t)pos >= max_len) return 0;

    for (uint16_t i = 0; i < doc->num_params; i++) {
        int n = snprintf(out_buf + pos, max_len - (size_t)pos, "%s\"%s\":%.5g",
                         (i > 0) ? "," : "", doc->params[i].key, doc->params[i].value);
        if (n < 0 || (size_t)(pos + n) >= max_len - 4) return 0;
        pos += n;
    }

    int tail = snprintf(out_buf + pos, max_len - (size_t)pos, "}}");
    if (tail < 0 || (size_t)(pos + tail) >= max_len) return 0;
    return (size_t)(pos + tail);
}

static const char *skip_ws(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++;
    return p;
}

static const char *parse_string(const char *p, const char *end, char *dst, size_t dst_sz)
{
    p = skip_ws(p, end);
    if (p >= end || *p != '"') return NULL;
    p++;
    size_t i = 0;
    while (p < end && *p != '"') {
        if (*p == '\\' && p + 1 < end) p++;
        if (dst && i + 1 < dst_sz) dst[i++] = *p;
        p++;
    }
    if (dst && dst_sz > 0) dst[i] = '\0';
    return (p < end && *p == '"') ? (p + 1) : NULL;
}

esp_err_t p4_patch_from_json(const char *json, size_t len, p4_patch_doc_t *out_doc)
{
    if (!json || len < 2 || !out_doc) return ESP_ERR_INVALID_ARG;
    p4_patch_doc_init(out_doc, "", "");

    const char *p = json;
    const char *end = json + len;

    /* Parse top-level metadata fields and "params":{...} object */
    while (p < end) {
        p = skip_ws(p, end);
        if (p >= end) break;
        if (*p == '"') {
            char key[32];
            const char *after = parse_string(p, end, key, sizeof(key));
            if (!after) break;
            p = skip_ws(after, end);
            if (p >= end || *p != ':') { p++; continue; }
            p = skip_ws(p + 1, end);

            if (strcmp(key, "name") == 0) {
                const char *nxt = parse_string(p, end, out_doc->name, sizeof(out_doc->name));
                if (nxt) p = nxt;
            } else if (strcmp(key, "synth") == 0) {
                const char *nxt = parse_string(p, end, out_doc->synth_id, sizeof(out_doc->synth_id));
                if (nxt) p = nxt;
            } else if (strcmp(key, "v") == 0) {
                char *ep = NULL;
                out_doc->version = (uint16_t)strtoul(p, &ep, 10);
                if (ep > p) p = ep;
            } else if (strcmp(key, "bpm") == 0) {
                char *ep = NULL;
                out_doc->bpm = strtof(p, &ep);
                if (ep > p) p = ep;
            } else if (strcmp(key, "swing") == 0) {
                char *ep = NULL;
                out_doc->swing = strtof(p, &ep);
                if (ep > p) p = ep;
            } else if (strcmp(key, "params") == 0 && p < end && *p == '{') {
                p++;
                while (p < end) {
                    p = skip_ws(p, end);
                    if (p >= end || *p == '}') { if (p < end) p++; break; }
                    if (*p == ',') { p++; continue; }
                    char pkey[24];
                    const char *pa = parse_string(p, end, pkey, sizeof(pkey));
                    if (!pa) break;
                    p = skip_ws(pa, end);
                    if (p >= end || *p != ':') break;
                    p = skip_ws(p + 1, end);
                    char *ep = NULL;
                    float val = strtof(p, &ep);
                    if (ep > p) {
                        p4_patch_doc_set(out_doc, pkey, val);
                        p = ep;
                    } else {
                        break;
                    }
                }
            }
        } else {
            p++;
        }
    }
    return ESP_OK;
}

esp_err_t p4_patch_save_file(const p4_patch_doc_t *doc, const char *path)
{
    if (!doc || !path) return ESP_ERR_INVALID_ARG;
    static char buf[2048];
    size_t n = p4_patch_to_json(doc, buf, sizeof(buf));
    if (n == 0) return ESP_ERR_NO_MEM;

    FILE *fp = fopen(path, "wb");
    if (!fp) return ESP_ERR_NOT_FOUND;
    size_t wr = fwrite(buf, 1, n, fp);
    fclose(fp);
    return (wr == n) ? ESP_OK : ESP_FAIL;
}

esp_err_t p4_patch_load_file(const char *path, p4_patch_doc_t *out_doc)
{
    if (!path || !out_doc) return ESP_ERR_INVALID_ARG;
    FILE *fp = fopen(path, "rb");
    if (!fp) return ESP_ERR_NOT_FOUND;

    static char buf[2048];
    size_t rd = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    buf[rd] = '\0';
    return p4_patch_from_json(buf, rd, out_doc);
}
