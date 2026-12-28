#include "p4synth/p4_diag.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_usb_midi.h"

#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"

static bool s_diag_started = false;

static void emit_diag_json(void)
{
    const esp_app_desc_t *app = esp_app_get_description();
    const esp_partition_t *run = esp_ota_get_running_partition();

    p4_audio_stats_t astat = {0};
    p4_audio_get_stats(&astat);

    p4_sd_status_t sdst = {0};
    p4_sd_get_status(&sdst);

    p4_usb_midi_status_t mst = {0};
    p4_usb_midi_get_status(&mst);

    nvs_stats_t nvs_st = {0};
    nvs_get_stats(NULL, &nvs_st);

    size_t sram_free  = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    size_t sram_min   = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
    size_t sram_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
    size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
    size_t psram_tot  = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
    uint32_t up_s     = (uint32_t)(esp_timer_get_time() / 1000000LL);

    p4_ota_slot_info_t slots[P4_OTA_MAX_SLOTS];
    size_t nslots = p4_ota_list_slots(slots, P4_OTA_MAX_SLOTS);

    printf("@@P4DIAG:{\"chip\":\"esp32p4\",\"sdk\":\"%s\","
           "\"app\":\"%s\",\"ver\":\"%s\",\"date\":\"%s\",\"slot\":\"%s\","
           "\"uptime_s\":%lu,\"reset_reason\":%d,"
           "\"dsp\":{\"cpu_pct\":%.2f,\"peak_pct\":%.2f,\"sr\":%lu,\"block\":%u,\"xruns\":%lu},"
           "\"mem\":{\"sram_free\":%u,\"sram_min\":%u,\"sram_total\":%u,\"psram_free\":%u,\"psram_total\":%u},"
           "\"nvs\":{\"used\":%u,\"free\":%u,\"total\":%u,\"namespaces\":%u},"
           "\"sd\":{\"mounted\":%s,\"total_mb\":%lu,\"free_mb\":%lu,\"samples\":%u,\"drums\":%u},"
           "\"disp\":{\"w\":%u,\"h\":%u,\"physical\":%s},"
           "\"sdio_online\":%s,\"midi_connected\":%s,\"slots\":[",
           p4synth_version_string(),
           app ? app->project_name : "unknown",
           app ? app->version : "0",
           app ? app->date : "",
           run ? run->label : "unknown",
           (unsigned long)up_s,
           (int)esp_reset_reason(),
           astat.cpu_load_pct, astat.cpu_peak_pct,
           (unsigned long)astat.sample_rate, (unsigned)astat.block_frames, (unsigned long)astat.xruns,
           (unsigned)sram_free, (unsigned)sram_min, (unsigned)sram_total,
           (unsigned)psram_free, (unsigned)psram_tot,
           (unsigned)nvs_st.used_entries, (unsigned)nvs_st.free_entries,
           (unsigned)nvs_st.total_entries, (unsigned)nvs_st.namespace_count,
           sdst.mounted ? "true" : "false",
           (unsigned long)sdst.total_mb, (unsigned long)sdst.free_mb,
           (unsigned)sdst.sample_count, (unsigned)sdst.drum_count,
           (unsigned)p4_display_width(), (unsigned)p4_display_height(),
           p4_display_is_physical_active() ? "true" : "false",
           p4_sdio_link_is_online() ? "true" : "false",
           mst.connected ? "true" : "false");

    for (size_t i = 0; i < nslots; i++) {
        printf("%s{\"label\":\"%s\",\"name\":\"%s\",\"ver\":\"%s\",\"valid\":%s,\"running\":%s,\"size\":%lu}",
               (i > 0) ? "," : "",
               slots[i].label, slots[i].app_name, slots[i].version,
               slots[i].valid ? "true" : "false",
               slots[i].running ? "true" : "false",
               (unsigned long)slots[i].size_bytes);
    }
    printf("]}\n");
    fflush(stdout);
}

static void emit_sd_ls_json(const char *rel)
{
    p4_sd_status_t sdst = {0};
    p4_sd_get_status(&sdst);

    char clean[96];
    if (!rel || rel[0] == '\0' || strcmp(rel, "/") == 0) {
        strcpy(clean, "/");
    } else {
        if (strstr(rel, "..")) {
            strcpy(clean, "/");
        } else if (rel[0] == '/') {
            snprintf(clean, sizeof(clean), "%.95s", rel);
        } else {
            snprintf(clean, sizeof(clean), "/%.94s", rel);
        }
    }

    char full[128];
    if (strcmp(clean, "/") == 0) {
        snprintf(full, sizeof(full), "%s", P4_SD_MOUNT_POINT);
    } else {
        snprintf(full, sizeof(full), "%s%s", P4_SD_MOUNT_POINT, clean);
    }

    printf("@@P4SDLS:{\"path\":\"%s\",\"mounted\":%s,\"total_mb\":%lu,\"free_mb\":%lu,\"entries\":[",
           clean, sdst.mounted ? "true" : "false",
           (unsigned long)sdst.total_mb, (unsigned long)sdst.free_mb);

    if (sdst.mounted) {
        DIR *d = opendir(full);
        if (d) {
            struct dirent *ent;
            int count = 0;
            while ((ent = readdir(d)) != NULL && count < 64) {
                if (ent->d_name[0] == '.') continue;
                char p[256];
                snprintf(p, sizeof(p), "%s/%.120s", full, ent->d_name);
                struct stat st = {0};
                stat(p, &st);
                bool is_dir = S_ISDIR(st.st_mode);
                printf("%s{\"name\":\"%s\",\"dir\":%s,\"size\":%lu}",
                       (count > 0) ? "," : "",
                       ent->d_name,
                       is_dir ? "true" : "false",
                       is_dir ? 0UL : (unsigned long)st.st_size);
                count++;
            }
            closedir(d);
        }
    }
    printf("]}\n");
    fflush(stdout);
}

static void p4_diag_task(void *arg)
{
    (void)arg;
    if (!uart_is_driver_installed(UART_NUM_0)) {
        const uart_config_t ucfg = {
            .baud_rate = 115200,
            .data_bits = UART_DATA_8_BITS,
            .parity    = UART_PARITY_DISABLE,
            .stop_bits = UART_STOP_BITS_1,
            .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
            .source_clk = UART_SCLK_DEFAULT,
        };
        uart_driver_install(UART_NUM_0, 1024, 0, 0, NULL, 0);
        uart_param_config(UART_NUM_0, &ucfg);
        uart_set_pin(UART_NUM_0, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    }
    ESP_LOGI("p4_diag", "p4-tools USB-Serial diagnostic listener ready (P4DIAG? / P4SDLS:)");
    char line[128];
    size_t pos = 0;
    uint8_t ch = 0;
    while (1) {
        int n = uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(100));
        if (n <= 0) continue;
        if (ch == '\r' || ch == '\n') {
            if (pos > 0) {
                line[pos] = '\0';
                if (strcmp(line, "P4DIAG?") == 0) {
                    emit_diag_json();
                } else if (strncmp(line, "P4SDLS:", 7) == 0) {
                    emit_sd_ls_json(line + 7);
                } else if (strcmp(line, "P4SDLS?") == 0) {
                    emit_sd_ls_json("/");
                } else if (strcmp(line, "P4REBOOT") == 0) {
                    p4_ota_reboot();
                }
                pos = 0;
            }
        } else if (pos + 1 < sizeof(line)) {
            line[pos++] = (char)ch;
        }
    }
}

esp_err_t p4_diag_start(void)
{
    if (s_diag_started) return ESP_OK;
    s_diag_started = true;
    xTaskCreatePinnedToCore(p4_diag_task, "p4_diag", 4096, NULL, 1, NULL, 0);
    return ESP_OK;
}
