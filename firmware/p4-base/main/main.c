#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"

#include "nova_engine.h"
#include "nova_ui.h"

static const char *TAG = "p4_nova_main";

static void on_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    nova_engine_handle_ctrl(id, value);
    if (src != P4_CTRL_SRC_WEBUI) {
        p4_sdio_link_send_ctrl(id, value);
    }
}

static void on_touch_event(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (ev->type == P4_TOUCH_TAP) {
        ESP_LOGI(TAG, "Touch TAP (%d,%d) src=%d", ev->x, ev->y, (int)ev->source);
        if (ev->y < 26) {
            /* Header bar: left cycles page, center toggles PLAY */
            if (ev->x < 105) {
                static int pg = 0;
                pg = (pg + 1) % NOVA_NUM_PAGES;
                p4_ctrl_set_value((uint16_t)(NOVA_CTRL_PG_MIX + pg), 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (ev->x < 155) {
                p4_ctrl_set_value(NOVA_CTRL_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE);
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE && ev->y >= 26) {
        /* Kaoss-style XY filter pad on screen drag: X = Cutoff, Y = Resonance */
        float norm_x = (float)ev->x / 239.0f;
        float norm_y = 1.0f - (float)(ev->y - 26) / 213.0f;
        p4_ctrl_set_value(NOVA_CTRL_CUTOFF, norm_x, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_RESO, norm_y, P4_CTRL_SRC_HARDWARE);
    }
}

static void on_midi_event(const p4_event_t *evt, const uint8_t raw[4], void *ctx)
{
    (void)raw;
    (void)ctx;
    if (evt->type == P4_EVT_CC) {
        p4_controls_handle_midi_cc((uint8_t)evt->id, evt->value);
    } else if (evt->type == P4_EVT_NOTE_ON) {
        ESP_LOGI(TAG, "USB-MIDI NOTE ON ch=%u note=%u vel=%.2f",
                 (unsigned)evt->channel, (unsigned)evt->id, evt->value);
    }
}

static void serial_cmd_task(void *arg)
{
    (void)arg;
    uart_driver_install(UART_NUM_0, 512, 0, 0, NULL, 0);
    char line[128];
    size_t pos = 0;

    while (1) {
        uint8_t ch = 0;
        if (uart_read_bytes(UART_NUM_0, &ch, 1, pdMS_TO_TICKS(100)) == 1) {
            if (ch == '\r' || ch == '\n') {
                if (pos > 0) {
                    line[pos] = '\0';
                    char ssid[33] = {0}, pass[65] = {0};
                    if (sscanf(line, "WIFI %32s %64s", ssid, pass) >= 1) {
                        bool ok = p4_sdio_link_set_wifi(ssid, pass);
                        ESP_LOGI(TAG, "Serial Wi-Fi provision '%s' -> C6 over SDIO: %s",
                                 ssid, ok ? "SENT" : "SDIO_OFFLINE");
                    }
                    pos = 0;
                }
            } else if (pos + 1 < sizeof(line)) {
                line[pos++] = (char)ch;
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-NOVA Flagship Layer 1 Groovebox & SD Workstation ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    /* 1. Initialize 240x240 Virtual Display framebuffer (in 32 MB PSRAM) + Layer 1 Touch */
    ESP_ERROR_CHECK(p4_display_init(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_gfx_clear(p4_rgb565(8, 12, 22));
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch_event, NULL));

    /* 2. Mount microSD card on SDMMC Slot 0 (non-fatal if no card inserted) */
    p4_sd_init();

    /* 3. Initialize P4-NOVA 4-track groovebox + load SD WAV samples/drums into PSRAM */
    nova_engine_init(cfg.sample_rate);
    nova_engine_load_sd_assets();

    /* 4. Register unified Layer 1 controls (Web UI widgets + optional physical HW) */
    ESP_ERROR_CHECK(p4_controls_init("P4-NOVA Groovebox (Layer 1)", "layer1_nova"));
    nova_ui_register_controls();
    p4_controls_set_callback(on_ctrl_changed, NULL);
    ESP_ERROR_CHECK(p4_controls_start_hw_scanner());
    nova_engine_sync_leds();

    /* 5. Bring up ES8311 (3.5mm headphone jack) + Core 1 hard-RT audio engine */
    p4_audio_config_t audio_cfg = {
        .sample_rate = cfg.sample_rate,
        .block_frames = cfg.block_frames,
        .volume_pct = 95,
        .enable_speaker_pa = true, /* NS4150B speaker active when 3.5mm headset is unplugged */
        .render_cb = nova_engine_render,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&audio_cfg));
    ESP_ERROR_CHECK(p4_audio_start());

    /* 6. Bring up Class-Compliant USB-MIDI 1.0 Host (Akai MPK Mini Mk4 on Rev 1.2 hub) */
    p4_usb_midi_config_t midi_cfg = P4_USB_MIDI_CONFIG_DEFAULT();
    midi_cfg.event_cb = on_midi_event;
    ESP_ERROR_CHECK(p4_usb_midi_start(&midi_cfg));

    /* 7. Bring up 4-bit SDIO link to onboard ESP32-C6 (p4-synth.local Web UI + Virtual Display) */
    /* Note: p4_sdio_link already posts Web Piano KEY_EVENTs directly to p4_audio_post_event() */
    ESP_ERROR_CHECK(p4_sdio_link_start());
    xTaskCreatePinnedToCore(serial_cmd_task, "serial_cmd", 4096, NULL, 3, NULL, 0);

    static nova_ui_snapshot_t snap;
    p4_audio_stats_t ast;
    p4_usb_midi_status_t mst;
    p4_sd_status_t sdt;
    uint32_t tick = 0;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(60)); /* ~16 FPS smooth oscilloscope & sequencer UI; p4_sdio_link harvests @ 30 Hz */
        nova_engine_get_snapshot(&snap);
        p4_audio_get_stats(&ast);
        p4_usb_midi_get_status(&mst);
        p4_sd_get_status(&sdt);

        nova_ui_render(&snap, &ast, &mst, &sdt);

        if ((++tick % 100U) == 0) {
            ESP_LOGI(TAG, "P4-NOVA cpu=%.2f%% (pk=%.2f%%) xruns=%lu | SD=%s (%d wav, %d drm) | MIDI=%s",
                     ast.cpu_load_pct, ast.cpu_peak_pct, (unsigned long)ast.xruns,
                     sdt.mounted ? "OK" : "none", snap.num_sd_samples, snap.num_sd_drums,
                     mst.connected ? mst.product_name : "none");
        }
    }
}
