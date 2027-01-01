/*
 * P4-Granular Pro — Flagship Polyphonic Stereo Granular Synthesizer
 *
 * Powered by P4-1 Layer 1 SDK on Waveshare ESP32-P4-WIFI6-DEV-KIT:
 *   - 32 simultaneous stereo grains across 6 polyphonic MIDI voices + Drone Hold
 *   - 6 grain window shapes + continuous tilt + 8-scale harmonic pitch quantizer
 *   - 8 built-in stereo PSRAM sound sources + microSD /sdcard/samples WAV library
 *   - Stereo SVF, 2 multi-wave LFOs, Juno Chorus, Ping-Pong Delay, Hall/Shimmer/Cloud Reverb
 *   - Native 1280x720 4-page HD UI + 10x EC11 encoders (rotation-only) + 2x Faders
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_splash.h"
#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_panel_hw.h"

#include "gran_engine.h"
#include "gran_ui.h"

static const char *TAG = "p4_granular";

static inline float clamp01f(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static void on_panel_hw_event(const p4_panel_event_t *evt, void *ctx)
{
    (void)ctx;
    if (!evt) return;

    if (evt->type == P4_PANEL_EVT_ENC_TURN) {
        static gran_snapshot_t s;
        gran_engine_get_snapshot(&s);
        float step = evt->value * 0.025f;

        /* Bottom 4 encoders (ENC 1..4) map directly to the 4 on-screen cards of the active page */
        if (evt->index < 4) {
            if (s.page == GRAN_PAGE_CLOUD) {
                switch (evt->index) {
                case 0: p4_ctrl_set_value(GCTRL_POS,     clamp01f(s.pos     + step), P4_CTRL_SRC_HARDWARE); break;
                case 1: p4_ctrl_set_value(GCTRL_SIZE,    clamp01f(s.size    + step), P4_CTRL_SRC_HARDWARE); break;
                case 2: p4_ctrl_set_value(GCTRL_DENSITY, clamp01f(s.density + step), P4_CTRL_SRC_HARDWARE); break;
                case 3: p4_ctrl_set_value(GCTRL_SPRAY,   clamp01f(s.spray   + step), P4_CTRL_SRC_HARDWARE); break;
                }
            } else if (s.page == GRAN_PAGE_GRAIN) {
                switch (evt->index) {
                case 0: p4_ctrl_set_value(GCTRL_PITCH,     clamp01f(s.pitch     + step), P4_CTRL_SRC_HARDWARE); break;
                case 1: p4_ctrl_set_value(GCTRL_PITCH_JIT, clamp01f(s.pitch_jit + step), P4_CTRL_SRC_HARDWARE); break;
                case 2: p4_ctrl_set_value(GCTRL_TILT,      clamp01f(s.tilt      + step), P4_CTRL_SRC_HARDWARE); break;
                case 3: p4_ctrl_set_value(GCTRL_REV_PROB,  clamp01f(s.rev_prob  + step), P4_CTRL_SRC_HARDWARE); break;
                }
            } else if (s.page == GRAN_PAGE_MOD) {
                switch (evt->index) {
                case 0: p4_ctrl_set_value(GCTRL_CUTOFF,     clamp01f(s.cutoff     + step), P4_CTRL_SRC_HARDWARE); break;
                case 1: p4_ctrl_set_value(GCTRL_RESO,       clamp01f(s.reso       + step), P4_CTRL_SRC_HARDWARE); break;
                case 2: p4_ctrl_set_value(GCTRL_LFO1_RATE,  clamp01f(s.lfo1_rate  + step), P4_CTRL_SRC_HARDWARE); break;
                case 3: p4_ctrl_set_value(GCTRL_LFO1_DEPTH, clamp01f(s.lfo1_depth + step), P4_CTRL_SRC_HARDWARE); break;
                }
            } else {
                switch (evt->index) {
                case 0: p4_ctrl_set_value(GCTRL_CHORUS_MIX, clamp01f(s.chorus_mix + step), P4_CTRL_SRC_HARDWARE); break;
                case 1: p4_ctrl_set_value(GCTRL_DLY_MIX,    clamp01f(s.dly_mix    + step), P4_CTRL_SRC_HARDWARE); break;
                case 2: p4_ctrl_set_value(GCTRL_REV_SIZE,   clamp01f(s.rev_size   + step), P4_CTRL_SRC_HARDWARE); break;
                case 3: p4_ctrl_set_value(GCTRL_REV_MIX,    clamp01f(s.rev_mix    + step), P4_CTRL_SRC_HARDWARE); break;
                }
            }
            return;
        }

        /* Left 2x3 Matrix (ENC 5..10): Always-on Global Cloud & Space Performance Controls */
        switch (evt->index) {
        case 4: p4_ctrl_set_value(GCTRL_POS,     clamp01f(s.pos     + step), P4_CTRL_SRC_HARDWARE); break;
        case 5: p4_ctrl_set_value(GCTRL_SIZE,    clamp01f(s.size    + step), P4_CTRL_SRC_HARDWARE); break;
        case 6: p4_ctrl_set_value(GCTRL_CUTOFF,  clamp01f(s.cutoff  + step), P4_CTRL_SRC_HARDWARE); break;
        case 7: p4_ctrl_set_value(GCTRL_RESO,    clamp01f(s.reso    + step), P4_CTRL_SRC_HARDWARE); break;
        case 8: p4_ctrl_set_value(GCTRL_DLY_MIX, clamp01f(s.dly_mix + step), P4_CTRL_SRC_HARDWARE); break;
        case 9: p4_ctrl_set_value(GCTRL_REV_MIX, clamp01f(s.rev_mix + step), P4_CTRL_SRC_HARDWARE); break;
        default: break;
        }
    } else if (evt->type == P4_PANEL_EVT_ENC_PUSH) {
        /* Rotation-only mode per hardware preference */
        return;
    } else if (evt->type == P4_PANEL_EVT_FADER_MOVE) {
        p4_ctrl_set_value(evt->index == 0 ? GCTRL_VOLUME : GCTRL_POS,
                          evt->value, P4_CTRL_SRC_HARDWARE);
    }
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)src;
    (void)ctx;
    gran_engine_handle_ctrl(id, v);
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    gran_ui_handle_touch(ev);
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw;
    (void)ctx;
    if (ev->type == P4_EVT_CC) p4_controls_handle_midi_cc((uint8_t)ev->id, ev->value);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-Granular Pro (32-Grain Polyphonic Stereo Cloud) ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-GRANULAR PRO",
        .subtitle = "32-GRAIN POLYPHONIC CLOUD",
        .version = "P4-1 LAYER 1 SDK",
        .theme = P4_SPLASH_GRANULAR,
        .accent_col = p4_rgb565(167, 139, 250),
        .accent2_col = p4_rgb565(56, 189, 248),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    p4_sd_init();
    gran_engine_init(cfg.sample_rate);
    gran_engine_scan_sd();

    ESP_ERROR_CHECK(p4_controls_init("P4-Granular Pro (Layer 1)", "layer1_granular"));
    gran_ui_register_controls();
    p4_controls_set_callback(on_ctrl, NULL);
    ESP_ERROR_CHECK(p4_controls_start_hw_scanner());

    p4_panel_hw_config_t panel_cfg = P4_PANEL_HW_CONFIG_DEFAULT();
    p4_panel_hw_init(&panel_cfg, on_panel_hw_event, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate,
        .block_frames = cfg.block_frames,
        .volume_pct = 95,
        .enable_speaker_pa = true,
        .render_cb = gran_engine_render,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(33));
        gran_ui_draw();
        p4_display_present();
    }
}
