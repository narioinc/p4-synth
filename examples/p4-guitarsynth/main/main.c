#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_audio_host.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_splash.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_sdio_link.h"

#include "guitar_dsp.h"
#include "guitar_ui.h"
#include "strata_drums.h"

static const char *TAG = "p4_strata";

static void on_touch_event(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    guitar_ui_handle_touch(ev);
}

static void guitar_render_cb(float *left, float *right, size_t num_frames,
                             const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)events;
    (void)num_events;
    (void)ctx;

    static float in_l[P4_AUDIO_MAX_BLOCK_FRAMES];
    static float in_r[P4_AUDIO_MAX_BLOCK_FRAMES];
    p4_usb_audio_host_read(in_l, in_r, num_frames);
    gsynth_process_block(in_l, in_r, left, right, num_frames);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-STRATA: 32-Engine USB Guitar Synthesizer & Studio FX ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    /* 1. Native 7" HD Display + Splash + 1:1 Touch */
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title       = "P4-STRATA",
        .subtitle    = "56-ENGINE GUITAR SYNTHESIZER",
        .version     = "P4-1 SYNTH LAYER 1 SDK",
        .theme       = P4_SPLASH_NOVA,
        .accent_col  = p4_rgb565(56, 189, 248),
        .accent2_col = p4_rgb565(251, 191, 36),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch_event, NULL));

    /* 2. microSD + Layer 1 Settings UI */
    p4_sd_init();
    guitar_ui_init();

    /* 3. Control registry (WebUI metadata only — pure touch knobs, no physical faders) */
    ESP_ERROR_CHECK(p4_controls_init("P4-STRATA Guitar Synth", "guitar_strata"));

    /* 4. Initialize 56-Engine Guitar Synth DSP + 16-Voice Drum Sequencer */
    strata_drums_init((float)cfg.sample_rate);
    gsynth_init((float)cfg.sample_rate);

    /* 5. Start USB Audio Class 1.0/2.0 Host in native High-Speed mode (NUX Mighty Plug Pro) */
    p4_usb_audio_host_config_t uac_cfg = P4_USB_AUDIO_HOST_CONFIG_DEFAULT();
    uac_cfg.force_full_speed = false;
    ESP_ERROR_CHECK(p4_usb_audio_host_start(&uac_cfg));

    /* 6. Start Core 1 ES8311 Audio Engine (unity gain for studio-clean guitar headroom) */
    p4_audio_config_t acfg = {
        .sample_rate       = cfg.sample_rate,
        .block_frames      = 128, /* 2.67 ms blocks: halves PSRAM overhead -> 0 xruns in AMBIENT! */
        .volume_pct        = 92,
        .enable_speaker_pa = true,
        .render_cb         = guitar_render_cb,
        .user_ctx          = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    p4_audio_set_gain(1.90f);
    ESP_ERROR_CHECK(p4_audio_start());

    /* 7. Companion C6 Wi-Fi / WebUI / OTA link */
    ESP_ERROR_CHECK(p4_sdio_link_start());

    static gsynth_telemetry_t tel;
    p4_usb_audio_host_status_t ust;
    p4_audio_stats_t ast;
    uint32_t frame = 0;

    while (1) {
        p4_usb_audio_host_get_status(&ust);
        p4_audio_get_stats(&ast);
        gsynth_get_telemetry(&tel);
        guitar_ui_draw(&ust, &ast, &tel);

        if ((++frame % 60) == 0) {
            const gsynth_engine_meta_t *m = gsynth_get_meta(gsynth_get_engine());
            ESP_LOGI(TAG, "ENG=#%02u(%s) USB=%s pkts=%lu fill=%lu ovr=%lu und=%lu DSP=%.1f%% XR=%lu",
                     (unsigned)(gsynth_get_engine() + 1), m->name,
                     ust.streaming ? ust.product_name : "WAIT",
                     (unsigned long)ust.rx_packets, (unsigned long)ust.ring_fill,
                     (unsigned long)ust.overruns, (unsigned long)ust.underruns,
                     ast.cpu_load_pct, (unsigned long)ast.xruns);
        }
        vTaskDelay(pdMS_TO_TICKS(66)); /* 15 FPS: halves PSRAM framebuffer traffic while keeping touch silky */
    }
}
