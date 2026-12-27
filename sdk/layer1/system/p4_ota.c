#include "p4synth/p4_ota.h"
#include "p4synth/p4_display_sinks.h"

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_app_format.h"
#include "esp_system.h"
#include "esp_log.h"

static const char *TAG = "p4_ota";

static esp_ota_handle_t        s_ota_handle = 0;
static const esp_partition_t  *s_ota_part   = NULL;
static bool                    s_ota_active = false;
static uint32_t                s_ota_written = 0;
static bool                    s_ota_inited = false;
static volatile bool           s_rollback_requested = false;

/* Delayed health-gate task: only confirms a newly booted OTA/SD firmware after it
 * survives 12 seconds cleanly. If the firmware crashes, panics, trips WDT, or calls
 * p4_ota_rollback_now() before then, the ESP-IDF bootloader automatically reverts
 * to the last known working firmware slot. */
static void p4_ota_verify_task(void *arg)
{
    (void)arg;
    for (int i = 0; i < 120; i++) {
        vTaskDelay(pdMS_TO_TICKS(100));
        if (s_rollback_requested) {
            vTaskDelete(NULL);
            return;
        }
    }
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        esp_err_t verr = esp_ota_mark_app_valid_cancel_rollback();
        ESP_LOGI(TAG, "Health gate passed (12s) -> confirmed '%s' (%s)",
                 running->label, esp_err_to_name(verr));
    }
    vTaskDelete(NULL);
}

void p4_ota_rollback_now(const char *reason)
{
    s_rollback_requested = true;
    ESP_LOGE(TAG, "Rolling back failing firmware (%s)...", reason ? reason : "fatal error");
    p4_display_prepare_reboot();
    vTaskDelay(pdMS_TO_TICKS(100));

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        ESP_LOGW(TAG, "Marking '%s' INVALID -> ESP-IDF automatic rollback to last working slot",
                 running->label);
        esp_ota_mark_app_invalid_rollback_and_reboot();
    }

    /* Fallback if image was already confirmed earlier: boot first valid in-flash ota_0..ota_2 */
    for (uint8_t i = 0; i < P4_OTA_MAX_SLOTS; i++) {
        esp_partition_subtype_t sub = (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + i);
        const esp_partition_t *p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, sub, NULL);
        if (!p || (running && p->address == running->address)) continue;
        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) == ESP_OK &&
            desc.magic_word == ESP_APP_DESC_MAGIC_WORD) {
            ESP_LOGW(TAG, "Fallback boot -> '%s' (%s)", p->label, desc.project_name);
            if (esp_ota_set_boot_partition(p) == ESP_OK) {
                esp_restart();
            }
        }
    }
    esp_restart();
}

esp_err_t p4_ota_init(void)
{
    if (s_ota_inited) return ESP_OK;
    s_ota_inited = true;

    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    if (running && esp_ota_get_state_partition(running, &state) == ESP_OK) {
        if (state == ESP_OTA_IMG_PENDING_VERIFY) {
            ESP_LOGW(TAG, "Booting unconfirmed image in '%s' — 12s rollback safety window active",
                     running->label);
            xTaskCreatePinnedToCore(p4_ota_verify_task, "p4_ota_vfy", 2560, NULL, 1, NULL, 0);
        }
    }

    p4_ota_slot_info_t slots[P4_OTA_MAX_SLOTS];
    size_t n = p4_ota_list_slots(slots, P4_OTA_MAX_SLOTS);
    ESP_LOGI(TAG, "Mandatory Multi-Slot OTA active (%u slots, hidden sd_slot=%s, running='%s'):",
             (unsigned)n, p4_ota_sd_has_hidden_slot() ? "YES" : "NO",
             running ? running->label : "unknown");
    for (size_t i = 0; i < n; i++) {
        ESP_LOGI(TAG, "  slot[%u] %s: %s (v%s)%s",
                 (unsigned)slots[i].index, slots[i].label,
                 slots[i].app_name, slots[i].valid ? slots[i].version : "-",
                 slots[i].running ? " [RUNNING]" : "");
    }

    /* Complete any pending sd_slot -> sd_slot NVS trampoline before synth starts */
    p4_ota_sd_check_trampoline();
    return ESP_OK;
}

static const esp_partition_t *find_slot_partition(uint8_t slot_idx)
{
    if (slot_idx >= P4_OTA_MAX_SLOTS) return NULL;
    esp_partition_subtype_t sub = (esp_partition_subtype_t)(ESP_PARTITION_SUBTYPE_APP_OTA_0 + slot_idx);
    return esp_partition_find_first(ESP_PARTITION_TYPE_APP, sub, NULL);
}

size_t p4_ota_list_slots(p4_ota_slot_info_t *out_slots, size_t max_slots)
{
    if (!out_slots || max_slots == 0) return 0;
    const esp_partition_t *running = esp_ota_get_running_partition();
    size_t count = 0;

    for (uint8_t i = 0; i < P4_OTA_MAX_SLOTS && count < max_slots; i++) {
        const esp_partition_t *p = find_slot_partition(i);
        if (!p) continue;

        p4_ota_slot_info_t *info = &out_slots[count++];
        memset(info, 0, sizeof(*info));
        info->index = i;
        info->running = (running && p->address == running->address);
        info->size_bytes = p->size;
        snprintf(info->label, sizeof(info->label), "%.15s", p->label);

        esp_app_desc_t desc;
        if (esp_ota_get_partition_description(p, &desc) == ESP_OK &&
            desc.magic_word == ESP_APP_DESC_MAGIC_WORD) {
            info->valid = true;
            snprintf(info->app_name, sizeof(info->app_name), "%.31s", desc.project_name);
            snprintf(info->version, sizeof(info->version), "%.31s", desc.version);
        } else {
            info->valid = false;
            snprintf(info->app_name, sizeof(info->app_name), "(empty)");
        }
    }
    return count;
}

size_t p4_ota_serialize_slots_json(char *out_buf, size_t out_size)
{
    if (!out_buf || out_size < 32) return 0;
    p4_ota_slot_info_t slots[P4_OTA_MAX_SLOTS];
    size_t n = p4_ota_list_slots(slots, P4_OTA_MAX_SLOTS);

    int pos = snprintf(out_buf, out_size, "{\"slots\":[");
    for (size_t i = 0; i < n && pos < (int)out_size - 96; i++) {
        pos += snprintf(out_buf + pos, out_size - (size_t)pos,
                        "%s{\"idx\":%u,\"label\":\"%s\",\"name\":\"%s\",\"ver\":\"%s\",\"valid\":%s,\"running\":%s}",
                        (i > 0) ? "," : "",
                        (unsigned)slots[i].index,
                        slots[i].label,
                        slots[i].app_name,
                        slots[i].version,
                        slots[i].valid ? "true" : "false",
                        slots[i].running ? "true" : "false");
    }
    pos += snprintf(out_buf + pos, out_size - (size_t)pos, "]}");
    return (size_t)pos;
}

esp_err_t p4_ota_switch_slot(uint8_t slot_idx)
{
    const esp_partition_t *p = find_slot_partition(slot_idx);
    if (!p) return ESP_ERR_NOT_FOUND;

    esp_app_desc_t desc;
    if (esp_ota_get_partition_description(p, &desc) != ESP_OK ||
        desc.magic_word != ESP_APP_DESC_MAGIC_WORD) {
        ESP_LOGW(TAG, "Slot %u (%s) has no valid firmware image", (unsigned)slot_idx, p->label);
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = esp_ota_set_boot_partition(p);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_set_boot_partition(%s) failed: %s", p->label, esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Switching P4 boot slot -> %s ('%s'), rebooting...", p->label, desc.project_name);
    p4_ota_reboot();
    return ESP_OK;
}

void p4_ota_reboot(void)
{
    ESP_LOGI(TAG, "Software reset requested — blanking display and rebooting ESP32-P4...");
    p4_display_prepare_reboot();
    vTaskDelay(pdMS_TO_TICKS(100));
    esp_restart();
}

esp_err_t p4_ota_begin(uint8_t slot_idx, uint32_t total_size)
{
    if (s_ota_active) p4_ota_abort();

    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *target = find_slot_partition(slot_idx);
    if (!target) {
        target = esp_ota_get_next_update_partition(NULL);
    }
    if (!target) return ESP_ERR_NOT_FOUND;
    if (running && target->address == running->address) {
        ESP_LOGW(TAG, "Cannot overwrite currently running slot %s; picking next slot", target->label);
        target = esp_ota_get_next_update_partition(NULL);
        if (!target) return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Starting wireless P4 OTA -> %s (expected %lu bytes)...",
             target->label, (unsigned long)total_size);
    /* Blank & turn off 7" DSI backlight before SPI Flash erase stalls PSRAM DPI DMA */
    p4_display_prepare_reboot();
    esp_err_t err = esp_ota_begin(target, total_size ? total_size : OTA_WITH_SEQUENTIAL_WRITES, &s_ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        return err;
    }
    s_ota_part = target;
    s_ota_active = true;
    s_ota_written = 0;
    return ESP_OK;
}

esp_err_t p4_ota_write(const void *data, size_t len)
{
    if (!s_ota_active || !data || len == 0) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_ota_write(s_ota_handle, data, len);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_write failed at %lu bytes: %s",
                 (unsigned long)s_ota_written, esp_err_to_name(err));
        p4_ota_abort();
        return err;
    }
    s_ota_written += (uint32_t)len;
    return ESP_OK;
}

esp_err_t p4_ota_end(bool set_boot_and_reboot)
{
    if (!s_ota_active) return ESP_ERR_INVALID_STATE;
    esp_err_t err = esp_ota_end(s_ota_handle);
    s_ota_active = false;
    s_ota_handle = 0;
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Wireless P4 OTA complete (%lu bytes written to %s)",
             (unsigned long)s_ota_written, s_ota_part ? s_ota_part->label : "?");
    if (set_boot_and_reboot && s_ota_part) {
        err = esp_ota_set_boot_partition(s_ota_part);
        if (err == ESP_OK) {
            ESP_LOGI(TAG, "Booting newly flashed synth in %s...", s_ota_part->label);
            vTaskDelay(pdMS_TO_TICKS(150));
            esp_restart();
        }
    }
    return err;
}

void p4_ota_abort(void)
{
    if (s_ota_active) {
        esp_ota_abort(s_ota_handle);
        s_ota_active = false;
        s_ota_handle = 0;
        s_ota_part = NULL;
    }
}

bool p4_ota_is_active(void)
{
    return s_ota_active;
}
