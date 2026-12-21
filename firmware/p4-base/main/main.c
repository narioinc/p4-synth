#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_dsp.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_sdio_link.h"

static const char *TAG = "p4_synth_main";
static volatile int s_last_note = -1;

static void post_note(uint8_t type, uint8_t note, float vel)
{
    p4_event_t ev = {
        .type = type,
        .channel = 0,
        .id = note,
        .value = vel,
        .sample_offset = 0,
    };
    p4_audio_post_event(&ev);
}

static void on_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    if (id == P4_POLY_CTRL_VOLUME) {
        p4_audio_set_volume((uint8_t)(value * 100.0f));
    }
    if (src != P4_CTRL_SRC_WEBUI) {
        p4_sdio_link_send_ctrl(id, value);
    }
}

static void on_midi_event(const p4_event_t *evt, const uint8_t raw[4], void *ctx)
{
    (void)raw;
    (void)ctx;
    if (evt->type == P4_EVT_NOTE_ON) {
        s_last_note = evt->id;
    } else if (evt->type == P4_EVT_CC) {
        p4_controls_handle_midi_cc((uint8_t)evt->id, evt->value);
    }
    if (evt->type == P4_EVT_NOTE_ON || evt->type == P4_EVT_NOTE_OFF || evt->type == P4_EVT_CC) {
        ESP_LOGI(TAG, "MIDI type=%u ch=%u id=%u val=%.2f",
                 (unsigned)evt->type, (unsigned)evt->channel, (unsigned)evt->id, evt->value);
    }
}

static void draw_virtual_ui(const p4_audio_stats_t *st, const p4_usb_midi_status_t *ms)
{
    const uint16_t bg     = p4_rgb565(10, 14, 24);
    const uint16_t panel  = p4_rgb565(18, 26, 44);
    const uint16_t accent = p4_rgb565(56, 189, 248);
    const uint16_t green  = p4_rgb565(34, 197, 94);
    const uint16_t white  = p4_rgb565(240, 244, 248);
    const uint16_t muted  = p4_rgb565(140, 160, 185);

    p4_gfx_fill_rect(0, 0, 240, 34, panel);
    p4_gfx_text(12, 10, "P4-1 SYNTH", accent, panel, 2);
    p4_gfx_rect(0, 0, 240, 240, accent);

    char line[32];
    snprintf(line, sizeof(line), "DSP: %4.1f%% PK:%4.1f%%", st->cpu_load_pct, st->cpu_peak_pct);
    p4_gfx_text(12, 48, line, white, bg, 1);

    snprintf(line, sizeof(line), "SR:%luHZ BLK:%u XR:%lu",
             (unsigned long)st->sample_rate, (unsigned)st->block_frames, (unsigned long)st->xruns);
    p4_gfx_text(12, 66, line, muted, bg, 1);

    /* USB-MIDI status */
    p4_gfx_fill_rect(10, 88, 220, 36, panel);
    p4_gfx_rect(10, 88, 220, 36, ms->connected ? green : muted);
    p4_gfx_text(18, 95, "USB-MIDI:", muted, panel, 1);
    snprintf(line, sizeof(line), "%.18s", ms->connected ? ms->product_name : "NO DEVICE");
    p4_gfx_text(18, 109, line, ms->connected ? green : white, panel, 1);

    /* Audio level bars */
    p4_gfx_text(12, 138, "OUT L", muted, bg, 1);
    p4_gfx_fill_rect(54, 138, 174, 10, panel);
    int wl = (int)(st->peak_l * 174.0f); if (wl > 174) wl = 174;
    if (wl > 0) p4_gfx_fill_rect(54, 138, wl, 10, green);

    p4_gfx_text(12, 156, "OUT R", muted, bg, 1);
    p4_gfx_fill_rect(54, 156, 174, 10, panel);
    int wr = (int)(st->peak_r * 174.0f); if (wr > 174) wr = 174;
    if (wr > 0) p4_gfx_fill_rect(54, 156, wr, 10, green);

    /* Last note & Layer 1 badge */
    if (s_last_note >= 0) {
        snprintf(line, sizeof(line), "LAST NOTE: %3d   ", s_last_note);
    } else {
        snprintf(line, sizeof(line), "PLAY MPK OR WEBUI");
    }
    p4_gfx_text(12, 184, line, accent, bg, 1);
    p4_gfx_text(12, 212, "LAYER 1 ESP-DSP SIMD", muted, bg, 1);

    p4_display_flush(false);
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
    ESP_LOGI(TAG, "=== P4-1 Synth Boot (Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2) ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    /* Initialize 240x240 Virtual Display framebuffer */
    ESP_ERROR_CHECK(p4_display_init(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_gfx_clear(p4_rgb565(10, 14, 24));

    /* Initialize 16-voice ESP-DSP PolyBLEP + Ping-Pong Delay synth & unified Layer 1 controls */
    ESP_ERROR_CHECK(p4_controls_init("P4-1 Poly Synth (Layer 1)", "layer1_dynamic"));
    p4_poly_synth_register_controls();
    p4_controls_set_callback(on_ctrl_changed, NULL);
    ESP_ERROR_CHECK(p4_controls_start_hw_scanner());

    p4_poly_synth_t *synth = p4_poly_synth_default();
    p4_poly_synth_init(synth, cfg.sample_rate);

    /* Bring up ES8311 (3.5mm headphone jack) + Core 1 real-time audio engine */
    p4_audio_config_t audio_cfg = {
        .sample_rate = cfg.sample_rate,
        .block_frames = cfg.block_frames,
        .volume_pct = 95,
        .enable_speaker_pa = false,
        .render_cb = p4_poly_synth_render,
        .user_ctx = synth,
    };
    ESP_ERROR_CHECK(p4_audio_init(&audio_cfg));
    ESP_ERROR_CHECK(p4_audio_start());

    /* Bring up Class-Compliant USB-MIDI 1.0 Host (Rev 1.2 CH334 hub + Akai MPK Mini Mk4) */
    p4_usb_midi_config_t midi_cfg = P4_USB_MIDI_CONFIG_DEFAULT();
    midi_cfg.event_cb = on_midi_event;
    ESP_ERROR_CHECK(p4_usb_midi_start(&midi_cfg));

    /* Bring up 4-bit SDIO link to onboard ESP32-C6 (p4-synth.local Web UI + Virtual Display) */
    ESP_ERROR_CHECK(p4_sdio_link_start());
    xTaskCreatePinnedToCore(serial_cmd_task, "serial_cmd", 4096, NULL, 3, NULL, 0);

    /* Startup Cmaj9 chord arpeggio */
    const uint8_t chord[] = {60, 64, 67, 71, 74};
    for (size_t i = 0; i < sizeof(chord); i++) {
        post_note(P4_EVT_NOTE_ON, chord[i], 0.8f);
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    vTaskDelay(pdMS_TO_TICKS(350));
    for (size_t i = 0; i < sizeof(chord); i++) {
        post_note(P4_EVT_NOTE_OFF, chord[i], 0.0f);
    }

    uint32_t tick = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(150));
        p4_audio_stats_t st;
        p4_usb_midi_status_t ms;
        p4_audio_get_stats(&st);
        p4_usb_midi_get_status(&ms);

        draw_virtual_ui(&st, &ms);

        if ((++tick % 20U) == 0) {
            ESP_LOGI(TAG, "RT cpu=%.2f%% (pk=%.2f%%) xruns=%lu | MIDI=%s | C6-SDIO=%s",
                     st.cpu_load_pct, st.cpu_peak_pct, (unsigned long)st.xruns,
                     ms.connected ? ms.product_name : "none",
                     p4_sdio_link_is_online() ? "ONLINE" : "waiting");
        }
    }
}
