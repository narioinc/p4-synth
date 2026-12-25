/*
 * P4-GROOVEBOX — Layer 1 Next-Gen Groovebox & Sampler Showcase
 *
 * Demonstrates the Phase 11 Layer 1 SDK modules simultaneously on ESP32-P4:
 *   1. p4_drums.h     — 8-Voice Analog 808/909 Drum Machine (zero samples)
 *   2. p4_sampler.h   — Multi-Zone PSRAM Rhodes E-Piano / SFZ Sampler
 *   3. p4_sequencer.h — Elektron-Style 8-Track Polyrhythmic Euclidean P-Lock Sequencer
 *   4. p4_tuning.h    — Microtonal Scala / Raga / Maqam / Just Intonation Tuning
 *   5. p4_convolver.h — Partitioned PIE FFT Convolution Reverb (Spring/Room/Cab IR)
 *   6. p4_pitch.h     — Stereo Shimmer Pitch-Shifter (+12/-12 semitones)
 *   7. p4_fx.h        — Buchla Wavefolder + 6-Stage All-Pass Phaser + Limiter
 *   8. p4_recorder.h  — Direct-to-SD Stereo 16-bit WAV Jam Recorder
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_drums.h"
#include "p4synth/p4_sampler.h"
#include "p4synth/p4_sequencer.h"
#include "p4synth/p4_tuning.h"
#include "p4synth/p4_convolver.h"
#include "p4synth/p4_pitch.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_recorder.h"
#include "p4synth/p4_midi_surface.h"

static const char *TAG = "p4_groovebox";

enum {
    CTRL_PLAY = 0,
    CTRL_BPM,
    CTRL_SWING,
    CTRL_EUCLID,
    CTRL_WAVEFOLD,
    CTRL_PHASER,
    CTRL_SHIMMER,
    CTRL_CONV_MIX,
    CTRL_IR_TYPE,
    CTRL_TUNING,
    CTRL_REC_WAV,
    CTRL_GAIN,
    CTRL_VOLUME,
};

static p4_drum_kit_t      s_drums;
static p4_sampler_t       s_sampler;
static p4_sequencer_t     s_seq;
static p4_tuning_t        s_tuning;
static p4_convolver_t     s_conv;
static p4_pitch_shifter_t s_shimmer;
static p4_wavefolder_t    s_wf;
static p4_phaser_t        s_phaser;
static p4_compressor_t    s_comp;

static volatile float s_wf_amt    = 0.15f;
static volatile float s_ph_amt    = 0.25f;
static volatile float s_shim_amt  = 0.20f;
static volatile float s_conv_amt  = 0.28f;
static volatile int   s_ir_preset = P4_IR_STUDIO_ROOM;
static volatile int   s_euclid_k  = 5;

static void IRAM_ATTR groove_render(float *out_l, float *out_r, size_t nframes,
                                    const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t e = 0; e < num_events; e++) {
        const p4_event_t *ev = &events[e];
        if (ev->type == P4_EVT_NOTE_ON) {
            if (ev->channel == 9) {
                p4_drums_trigger_midi(&s_drums, (uint8_t)ev->id, ev->value);
            } else {
                p4_sampler_note_on(&s_sampler, (uint8_t)ev->id, ev->value);
            }
        } else if (ev->type == P4_EVT_NOTE_OFF && ev->channel != 9) {
            p4_sampler_note_off(&s_sampler, (uint8_t)ev->id);
        }
    }

    p4_tuning_tick_drift(&s_tuning, (float)nframes / 48000.0f);

    /* Render multi-sampled E-Piano + 808/909 Drum Machine */
    p4_sampler_process_block(&s_sampler, out_l, out_r, nframes);
    p4_drums_process_block(&s_drums, out_l, out_r, nframes);

    /* Stereo FX Chain: Buchla Wavefolder -> 6-Stage Phaser -> Shimmer -> FFT Convolver -> Limiter */
    p4_wavefolder_set(&s_wf, 1.0f + s_wf_amt * 4.5f, 0.08f, s_wf_amt * 0.7f);
    p4_phaser_set(&s_phaser, 0.45f, 0.75f, 0.45f, s_ph_amt);
    p4_pitch_set(&s_shimmer, 12.0f, s_shim_amt, 0.38f);
    p4_convolver_set_mix(&s_conv, s_conv_amt);

    p4_wavefolder_process_block(&s_wf, out_l, out_r, nframes);
    p4_phaser_process_block(&s_phaser, out_l, out_r, nframes);
    p4_pitch_process_block(&s_shimmer, out_l, out_r, nframes);
    p4_convolver_process_block(&s_conv, out_l, out_r, nframes);
    p4_comp_process_block(&s_comp, out_l, out_r, nframes);

    /* Lock-free push to Direct-to-SD Stereo WAV Recorder */
    p4_recorder_push_block(out_l, out_r, nframes);
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    switch (id) {
        case CTRL_PLAY:
            p4_seq_set_running(&s_seq, v > 0.5f);
            p4_ctrl_set_led(CTRL_PLAY, v > 0.5f ? 255 : 0);
            break;
        case CTRL_BPM:
            p4_seq_set_tempo(&s_seq, 65.0f + v * 115.0f, s_seq.swing);
            break;
        case CTRL_SWING:
            p4_seq_set_tempo(&s_seq, s_seq.bpm, v * 0.35f);
            break;
        case CTRL_EUCLID: {
            int k = 1 + (int)(v * 11.99f);
            if (k != s_euclid_k) {
                s_euclid_k = k;
                p4_seq_euclidean(&s_seq, 0, (uint8_t)k, 16, 0, 36, 118); /* Kick */
                p4_seq_euclidean(&s_seq, 2, (uint8_t)((k + 3) % 13 + 3), 16, 2, 42, 92); /* CHH */
            }
            break;
        }
        case CTRL_WAVEFOLD: s_wf_amt = v; break;
        case CTRL_PHASER:   s_ph_amt = v; break;
        case CTRL_SHIMMER:  s_shim_amt = v; break;
        case CTRL_CONV_MIX: s_conv_amt = v; break;
        case CTRL_IR_TYPE: {
            int p = (int)(v * 2.99f);
            if (p != s_ir_preset) {
                s_ir_preset = p;
                p4_convolver_load_preset(&s_conv, (p4_ir_preset_t)p);
            }
            break;
        }
        case CTRL_TUNING:
            p4_tuning_load_preset(&s_tuning, (p4_tuning_preset_t)((int)(v * (float)(P4_TUNE_COUNT - 1) + 0.5f)));
            break;
        case CTRL_REC_WAV:
            if (v > 0.5f) {
                if (!p4_recorder_is_recording()) p4_recorder_start(NULL);
            } else {
                if (p4_recorder_is_recording()) p4_recorder_stop();
            }
            p4_ctrl_set_led(CTRL_REC_WAV, p4_recorder_is_recording() ? 255 : 0);
            break;
        case CTRL_GAIN:   p4_audio_set_gain(0.8f + v * 3.2f); break;
        case CTRL_VOLUME: p4_audio_set_volume((uint8_t)(v * 100.0f)); break;
        default: break;
    }
}

static void on_surface(const p4_surface_event_t *sev, void *ctx)
{
    (void)ctx;
    static const uint16_t kmap[8] = {
        CTRL_BPM, CTRL_SWING, CTRL_EUCLID, CTRL_WAVEFOLD,
        CTRL_PHASER, CTRL_SHIMMER, CTRL_CONV_MIX, CTRL_GAIN
    };
    if (sev->type == P4_SURF_EVT_KNOB && sev->index < 8) {
        p4_ctrl_set_value(kmap[sev->index], sev->value, P4_CTRL_SRC_USB_MIDI);
    } else if (sev->type == P4_SURF_EVT_PAD_DOWN) {
        static const uint8_t pad_drums[8] = { 36, 38, 39, 42, 46, 45, 37, 56 };
        p4_event_t ev = { .type = P4_EVT_NOTE_ON, .channel = 9, .id = pad_drums[sev->index & 7u], .value = sev->value };
        p4_audio_post_event(&ev);
    } else if (sev->type == P4_SURF_EVT_TRANSPORT) {
        if (sev->index == 0) p4_ctrl_set_value(CTRL_PLAY, s_seq.running ? 0.0f : 1.0f, P4_CTRL_SRC_USB_MIDI);
        if (sev->index == 2) p4_ctrl_set_value(CTRL_REC_WAV, p4_recorder_is_recording() ? 0.0f : 1.0f, P4_CTRL_SRC_USB_MIDI);
    }
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    if (p4_surface_process_midi(ev)) return;
    p4_audio_post_event(ev);
}

static void draw_ui(void)
{
    uint16_t bg = p4_rgb565(8, 12, 22);
    uint16_t hdr = p4_rgb565(18, 26, 46);
    uint16_t cyan = p4_rgb565(56, 189, 248);
    uint16_t amber = p4_rgb565(251, 191, 36);
    uint16_t green = p4_rgb565(52, 211, 153);
    uint16_t red = p4_rgb565(248, 113, 113);
    uint16_t dim = p4_rgb565(30, 41, 59);

    p4_gfx_fill_rect(0, 0, 240, 26, hdr);
    p4_gfx_text(8, 9, "P4-GROOVEBOX", cyan, hdr, 1);
    char bpm_s[16];
    snprintf(bpm_s, sizeof(bpm_s), "%d BPM", (int)s_seq.bpm);
    p4_gfx_text(168, 9, bpm_s, amber, hdr, 1);

    /* Draw 4-track x 16-step Euclidean pattern grid */
    p4_gfx_fill_rect(0, 26, 240, 184, bg);
    static const char *tlabels[4] = { "BD", "SD", "HH", "EP" };
    for (int t = 0; t < 4; t++) {
        int y = 42 + t * 38;
        p4_gfx_text(6, y + 8, tlabels[t], cyan, bg, 1);
        for (int s = 0; s < 16; s++) {
            int x = 28 + s * 13;
            bool act = s_seq.tracks[t].steps[s].active;
            bool cur = s_seq.running && (s_seq.tracks[t].cur_step == (uint8_t)s);
            uint16_t col = cur ? amber : (act ? green : dim);
            p4_gfx_fill_rect(x, y, 10, 24, col);
        }
    }

    p4_gfx_fill_rect(0, 210, 240, 30, hdr);
    char foot[64];
    if (p4_recorder_is_recording()) {
        snprintf(foot, sizeof(foot), "REC %.1fs | %.18s", p4_recorder_elapsed_sec(), s_tuning.name);
        p4_gfx_text(6, 220, foot, red, hdr, 1);
    } else {
        snprintf(foot, sizeof(foot), "E(%d,16) | %.18s", s_euclid_k, s_tuning.name);
        p4_gfx_text(6, 220, foot, cyan, hdr, 1);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-GROOVEBOX Layer 1 Showcase ===");
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init(240, 240));
    ESP_ERROR_CHECK(p4_touch_init(NULL));

    p4_sd_init();
    p4_drums_init(&s_drums, 48000.0f);
    p4_sampler_init(&s_sampler, 48000.0f);
    if (p4_sampler_load_sfz(&s_sampler, "/sdcard/instruments/default.sfz") <= 0) {
        p4_sampler_load_builtin_epiano(&s_sampler);
    }
    p4_tuning_init(&s_tuning);
    p4_convolver_init(&s_conv, 48000.0f);
    p4_pitch_init(&s_shimmer, 48000.0f);
    p4_wavefolder_init(&s_wf);
    p4_phaser_init(&s_phaser, 48000.0f);
    p4_comp_init(&s_comp, 48000.0f);
    p4_recorder_init(48000);

    /* Default Euclidean 4-track groove (stopped until PLAY toggled) */
    p4_seq_init(&s_seq, 118.0f, NULL, NULL);
    p4_seq_config_track(&s_seq, 0, 16, 9);
    p4_seq_config_track(&s_seq, 1, 16, 9);
    p4_seq_config_track(&s_seq, 2, 16, 9);
    p4_seq_config_track(&s_seq, 3, 16, 0);
    p4_seq_euclidean(&s_seq, 0, 5, 16, 0, 36, 118); /* Kick */
    p4_seq_euclidean(&s_seq, 1, 2, 16, 4, 38, 108); /* Snare */
    p4_seq_euclidean(&s_seq, 2, 9, 16, 1, 42, 90);  /* Closed Hat */
    p4_seq_set_step(&s_seq, 3, 0,  true, 60, 95, 100, 1);
    p4_seq_set_step(&s_seq, 3, 6,  true, 63, 88, 85,  1);
    p4_seq_set_step(&s_seq, 3, 10, true, 67, 92, 90,  1);
    p4_seq_set_step(&s_seq, 3, 14, true, 70, 86, 75,  1);
    p4_surface_init(on_surface, NULL);

    ESP_ERROR_CHECK(p4_controls_init("P4-GROOVEBOX (808+Sampler+Euclid)", "layer1_groovebox"));
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_PLAY,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "Seq",    .label = "PLAY",     .def = 0.0f,  .toggle = true, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_BPM,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Seq",    .label = "BPM",      .def = 0.46f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_SWING,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Seq",    .label = "Swing",    .def = 0.15f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_EUCLID,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Seq",    .label = "Euclid K", .def = 0.36f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_WAVEFOLD, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Wavefold", .def = 0.15f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_PHASER,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Phaser",   .def = 0.25f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_SHIMMER,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Shimmer",  .def = 0.20f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_CONV_MIX, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Conv IR",  .def = 0.28f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_IR_TYPE,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "IR Type",  .def = 0.45f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_TUNING,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Tune",   .label = "Tuning",   .def = 0.00f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_REC_WAV,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "SD Rec", .label = "REC WAV",  .def = 0.0f,  .toggle = true, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_GAIN,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Master", .label = "Gain",     .def = 0.45f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,   .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Master", .label = "Master",   .def = 0.92f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) p4_ctrl_register(&ctrls[i]);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = 48000,
        .block_frames = 64,
        .volume_pct = 92,
        .enable_speaker_pa = true,
        .render_cb = groove_render,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    p4_audio_set_gain(2.2f);
    ESP_ERROR_CHECK(p4_audio_start());

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.forward_to_audio = false;
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    uint32_t ui_div = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(4));
        p4_seq_tick(&s_seq, (uint64_t)esp_timer_get_time());
        p4_recorder_service();
        if ((++ui_div % 9u) == 0u) {
            draw_ui();
            p4_display_present();
        }
    }
}
