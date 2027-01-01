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
#include "p4synth/p4_splash.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_panel_hw.h"
#include "esp_timer.h"

#include "nova_engine.h"
#include "nova_ui.h"

static const char *TAG = "p4_nova_main";

static inline float clamp01f(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static void on_panel_hw_event(const p4_panel_event_t *evt, void *ctx)
{
    (void)ctx;
    if (!evt) return;

    if (evt->type == P4_PANEL_EVT_ENC_TURN) {
        static nova_ui_snapshot_t s;
        nova_engine_get_snapshot(&s);
        const nova_track_cfg_t *t = &s.tracks[s.active_track];
        float step = evt->value * 0.025f; /* 2.5% per detent, velocity-accelerated on fast turns */
        float click = (evt->value > 0.0f) ? 1.0f : -1.0f;

        /* On FX page: bottom 4 encoders (ENC 1..4) control the 4 params of the selected FX slot! */
        if (s.page == NOVA_PAGE_FX && evt->index < 4) {
            nova_fx_rack_step_param(s.fx_rack.selected_slot, evt->index, step);
            return;
        }

        switch (evt->index) {
        /* Bottom row under 7" display (ENC 1..4): Sound Sculpting */
        case 0: /* ENC 1: Filter Cutoff */
            p4_ctrl_set_value(NOVA_CTRL_CUTOFF, clamp01f(t->cutoff + step), P4_CTRL_SRC_HARDWARE);
            break;
        case 1: /* ENC 2: Filter Resonance */
            p4_ctrl_set_value(NOVA_CTRL_RESO,   clamp01f(t->reso + step),   P4_CTRL_SRC_HARDWARE);
            break;
        case 2: /* ENC 3: Osc Shape / Wave */
            p4_ctrl_set_value(NOVA_CTRL_SHAPE,  clamp01f(t->shape + step),  P4_CTRL_SRC_HARDWARE);
            break;
        case 3: /* ENC 4: Timbre / FM Index */
            p4_ctrl_set_value(NOVA_CTRL_TIMBRE, clamp01f(t->timbre + step), P4_CTRL_SRC_HARDWARE);
            break;
        /* Left 2x3 Matrix (ENC 5..10): Navigation, Mix & FX */
        case 4: /* ENC 5: Active Track Select (1..8) */
            p4_ctrl_set_value(NOVA_CTRL_TRK_ENC, click, P4_CTRL_SRC_HARDWARE);
            break;
        case 5: /* ENC 6: Voice / Preset Select */
            p4_ctrl_set_value(NOVA_CTRL_SMP_ENC, click, P4_CTRL_SRC_HARDWARE);
            break;
        case 6: { /* ENC 7: BPM Tempo (60..200 BPM -> 0..1) */
            float bpm_norm = (s.bpm - 60.0f) / 140.0f;
            p4_ctrl_set_value(NOVA_CTRL_BPM, clamp01f(bpm_norm + evt->value * (1.0f / 140.0f)), P4_CTRL_SRC_HARDWARE);
            break;
        }
        case 7: /* ENC 8: Active Track Volume */
            p4_ctrl_set_value(NOVA_CTRL_TRK_VOL, clamp01f(t->volume + step), P4_CTRL_SRC_HARDWARE);
            break;
        case 8: /* ENC 9: Stereo Delay Mix */
            p4_ctrl_set_value(NOVA_CTRL_DLY_MIX, clamp01f(s.delay_mix + step), P4_CTRL_SRC_HARDWARE);
            break;
        case 9: /* ENC 10: Stereo Reverb Mix */
            p4_ctrl_set_value(NOVA_CTRL_REV_MIX, clamp01f(s.reverb_mix + step), P4_CTRL_SRC_HARDWARE);
            break;
        default:
            break;
        }
    } else if (evt->type == P4_PANEL_EVT_ENC_PUSH) {
        /* Encoder push-clicks disabled for now (rotation-only mode) */
        return;
    } else if (evt->type == P4_PANEL_EVT_HTTM_PRESS) {
        switch (evt->index) {
        case P4_HTTM_PLAY:  p4_ctrl_set_value(NOVA_CTRL_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE); break;
        case P4_HTTM_PAUSE: p4_ctrl_set_value(NOVA_CTRL_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE); break;
        case P4_HTTM_REC:   p4_ctrl_set_value(NOVA_CTRL_REC,  1.0f, P4_CTRL_SRC_HARDWARE); break;
        case P4_HTTM_MUTE:  p4_ctrl_set_value(NOVA_CTRL_MUTE, 1.0f, P4_CTRL_SRC_HARDWARE); break;
        default: break;
        }
    } else if (evt->type == P4_PANEL_EVT_FADER_MOVE) {
        p4_ctrl_set_value(evt->index == 0 ? NOVA_CTRL_VOLUME : NOVA_CTRL_DRIVE,
                          evt->value, P4_CTRL_SRC_HARDWARE);
    }
}

static void on_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)src;
    (void)ctx;
    nova_engine_handle_ctrl(id, value);
    /* Bidirectional WebUI sync is handled centrally once by p4_controls.c (no double-send!) */
}

static void on_touch_event(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    nova_ui_handle_touch(ev);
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

    /* 1. Initialize Native HD Display (1280x720 on Waveshare 7-DSI-TOUCH-A, or 240x240 WebUI fallback) + 1:1 Touch */
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-NOVA",
        .subtitle = "8-TRACK POLYPHONIC GROOVEBOX",
        .version = "P4-1 SYNTH LAYER 1 SDK",
        .theme = P4_SPLASH_NOVA,
        .accent_col = p4_rgb565(56, 189, 248),
        .accent2_col = p4_rgb565(167, 139, 250),
        .duration_ms = 1100,
    };
    p4_splash_show(&splash);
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
    p4_panel_hw_config_t panel_cfg = P4_PANEL_HW_CONFIG_DEFAULT();
    p4_panel_hw_init(&panel_cfg, on_panel_hw_event, NULL);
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
    nova_engine_load_settings();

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
        vTaskDelay(pdMS_TO_TICKS(33)); /* Smooth 30 FPS oscilloscope & sequencer UI -> double-buffered present! */
        p4_panel_hw_poll((uint64_t)esp_timer_get_time());
        nova_engine_get_snapshot(&snap);
        p4_audio_get_stats(&ast);
        p4_usb_midi_get_status(&mst);
        p4_sd_get_status(&sdt);

        nova_ui_render(&snap, &ast, &mst, &sdt);
        p4_display_present();

        if ((++tick % 100U) == 0) {
            ESP_LOGI(TAG, "P4-NOVA cpu=%.2f%% (pk=%.2f%%) xruns=%lu | SD=%s (%d wav, %d drm) | MIDI=%s",
                     ast.cpu_load_pct, ast.cpu_peak_pct, (unsigned long)ast.xruns,
                     sdt.mounted ? "OK" : "none", snap.num_sd_samples, snap.num_sd_drums,
                     mst.connected ? mst.product_name : "none");
        }
    }
}
