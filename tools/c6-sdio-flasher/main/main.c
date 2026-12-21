#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_loader.h"
#include "esp32_sdio_port.h"

static const char *TAG = "c6_sdio_flasher";

extern const uint8_t bootloader_start[] asm("_binary_bootloader_bin_start");
extern const uint8_t bootloader_end[]   asm("_binary_bootloader_bin_end");
extern const uint8_t part_start[]       asm("_binary_partition_table_bin_start");
extern const uint8_t part_end[]         asm("_binary_partition_table_bin_end");
extern const uint8_t app_start[]        asm("_binary_p4_synth_c6_radio_bin_start");
extern const uint8_t app_end[]          asm("_binary_p4_synth_c6_radio_bin_end");

static esp_loader_error_t flash_binary(const char *label, const uint8_t *bin, size_t size, uint32_t addr)
{
    ESP_LOGI(TAG, "Flashing %s (%u bytes) at 0x%06lX...", label, (unsigned)size, (unsigned long)addr);
    esp_loader_error_t err = esp_loader_flash_start(addr, size, 1024);
    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "flash_start(%s) failed: %d", label, err);
        return err;
    }

    static uint8_t chunk_buf[1024] __attribute__((aligned(4)));
    size_t written = 0;
    while (written < size) {
        size_t chunk = (size - written) > sizeof(chunk_buf) ? sizeof(chunk_buf) : (size - written);
        memcpy(chunk_buf, bin + written, chunk);
        err = esp_loader_flash_write(chunk_buf, chunk);
        if (err != ESP_LOADER_SUCCESS) {
            ESP_LOGE(TAG, "flash_write(%s) failed at %u: %d", label, (unsigned)written, err);
            return err;
        }
        written += chunk;
        if ((written % (64 * 1024)) == 0 || written == size) {
            ESP_LOGI(TAG, "  %s: %u / %u bytes (%u%%)", label, (unsigned)written, (unsigned)size,
                     (unsigned)((written * 100U) / size));
        }
    }
    return ESP_LOADER_SUCCESS;
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4 -> C6 SDIO Flasher (Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2) ===");
    ESP_LOGI(TAG, "SHORT the C6 BOOT jumper/pins now — connecting over SDIO (GPIO14-19, RST=54)...");

    const loader_esp32_sdio_config_t sdio_cfg = {
        .slot = SDMMC_HOST_SLOT_1,
        .max_freq_khz = SDMMC_FREQ_DEFAULT,
        .reset_trigger_pin = 54,
        .boot_pin = 2, /* Unused dummy pin; user shorts C6 BOOT header manually */
        .sdio_d0_pin = 14,
        .sdio_d1_pin = 15,
        .sdio_d2_pin = 16,
        .sdio_d3_pin = 17,
        .sdio_clk_pin = 18,
        .sdio_cmd_pin = 19,
        .bus_width = SDIO_4BIT,
    };

    if (loader_port_esp32_sdio_init(&sdio_cfg) != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "SDIO port init failed!");
        return;
    }

    esp_loader_connect_args_t connect_cfg = ESP_LOADER_CONNECT_DEFAULT();
    esp_loader_error_t err = ESP_LOADER_ERROR_TIMEOUT;
    for (int attempt = 1; attempt <= 25; attempt++) {
        ESP_LOGI(TAG, "Attempt %d/25: resetting C6 into SDIO download mode (keep C6 BOOT shorted to GND)...", attempt);
        err = esp_loader_connect(&connect_cfg);
        if (err == ESP_LOADER_SUCCESS) {
            break;
        }
        ESP_LOGW(TAG, "  esp_loader_connect returned %d", (int)err);
        vTaskDelay(pdMS_TO_TICKS(800));
    }

    if (err != ESP_LOADER_SUCCESS) {
        ESP_LOGE(TAG, "Could not connect to ESP32-C6 over SDIO! Check C6 BOOT+GND jumper.");
        return;
    }

    ESP_LOGI(TAG, "Connected to target chip=%d over SDIO! You may release C6 BOOT now.", esp_loader_get_target());

    /* Clear NVS header (0x9000) and otadata (0x19000) so C6 boots ota_0 with fresh Wi-Fi defaults */
    static uint8_t ff_block[0x2000];
    memset(ff_block, 0xFF, sizeof(ff_block));

    if (flash_binary("bootloader", bootloader_start, (size_t)(bootloader_end - bootloader_start), 0x0) == ESP_LOADER_SUCCESS &&
        flash_binary("partition-table", part_start, (size_t)(part_end - part_start), 0x8000) == ESP_LOADER_SUCCESS &&
        flash_binary("nvs-clear", ff_block, 0x1000, 0x9000) == ESP_LOADER_SUCCESS &&
        flash_binary("otadata-clear", ff_block, sizeof(ff_block), 0x19000) == ESP_LOADER_SUCCESS &&
        flash_binary("p4_synth_c6_radio", app_start, (size_t)(app_end - app_start), 0x20000) == ESP_LOADER_SUCCESS) {
        esp_loader_flash_finish(false);
        ESP_LOGI(TAG, "SUCCESS! ESP32-C6 flashed over SDIO. Resetting C6 into new firmware...");
        esp_loader_reset_target();
        ESP_LOGI(TAG, "C6_SDIO_FLASH_DONE — you can now re-flash P4 firmware!");
    } else {
        ESP_LOGE(TAG, "C6 SDIO flashing failed!");
    }

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
