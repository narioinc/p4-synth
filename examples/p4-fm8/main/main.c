/*
 * P4-FM8 — Layer 1 Reference Synth (8-Operator Polyphonic DX/FM Synthesizer)
 *
 * Showcases ESP32-P4 floating-point headroom on Core 1:
 *   - 6-voice x 8-operator FM engine (48 simultaneous sine operators @ 48 kHz!)
 *   - 4 classic FM topologies:
 *       0: Dual 4-Op Stack (EPiano / Bell)
 *       1: 3-Mod -> Carrier + 4-Op Parallel (Lush Pad / Brass)
 *       2: Deep 8-Op Serial Chain (Metallic / Bass)
 *       3: Additive 8-Harmonic Organ / Choir
 *   - Interactive 240x240 operator routing diagram + Touch XY Index/Detune pad
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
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
#include "p4synth/p4_ota.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"

static const char *TAG = "p4_fm8";

#define FM8_VOICES 6
#define FM8_OPS    8
#define SIN_LEN    1024
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum {
    CTRL_ALGO = 0,
    CTRL_INDEX,
    CTRL_RATIO,
    CTRL_FEEDBACK,
    CTRL_DETUNE,
    CTRL_ATTACK,
    CTRL_DECAY,
    CTRL_RELEASE,
    CTRL_GAIN,
    CTRL_VOLUME,
};

typedef struct {
    bool   active;
    bool   gate;
    uint8_t note;
    float  vel;
    float  freq;
    float  env;
    float  mod_env;
    float  phase[FM8_OPS];
    float  fb_prev;
} fm8_voice_t;

static float s_sin_lut[SIN_LEN];
static fm8_voice_t s_voices[FM8_VOICES];
static int s_next_voice = 0;

static volatile int   s_algo     = 0;
static volatile float s_index    = 0.42f;
static volatile float s_ratio    = 0.35f;
static volatile float s_feedback = 0.25f;
static volatile float s_detune   = 0.12f;
static volatile float s_attack   = 0.02f;
static volatile float s_decay    = 0.35f;
static volatile float s_release  = 0.28f;
static volatile float s_vol      = 0.90f;

static inline float fast_sin(float ph)
{
    ph -= floorf(ph);
    uint32_t idx = (uint32_t)(ph * (float)SIN_LEN) & (SIN_LEN - 1u);
    return s_sin_lut[idx];
}

static void note_on(uint8_t note, float vel)
{
    int slot = -1;
    for (int i = 0; i < FM8_VOICES; i++) {
        if (!s_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_next_voice;
        s_next_voice = (s_next_voice + 1) % FM8_VOICES;
    }
    fm8_voice_t *v = &s_voices[slot];
    bool silent = (!v->active || v->env < 0.01f);
    if (silent) {
        memset(v, 0, sizeof(*v));
    }
    v->active = true;
    v->gate = true;
    v->note = note;
    v->vel = vel;
    v->freq = 440.0f * powf(2.0f, ((float)note - 69.0f) / 12.0f);
    v->mod_env = 1.0f;
}

static void note_off(uint8_t note)
{
    for (int i = 0; i < FM8_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].note == note) {
            s_voices[i].gate = false;
        }
    }
}

static void IRAM_ATTR fm8_render(float *out_l, float *out_r, size_t nframes,
                                 const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t e = 0; e < num_events; e++) {
        if (events[e].type == P4_EVT_NOTE_ON) note_on((uint8_t)events[e].id, events[e].value);
        else if (events[e].type == P4_EVT_NOTE_OFF) note_off((uint8_t)events[e].id);
    }

    static const float base_ratios[FM8_OPS] = { 1.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 7.0f, 0.5f };
    const float inv_sr = 1.0f / 48000.0f;
    const float atk_inc = 1.0f / (48.0f + s_attack * 24000.0f);
    const float rel_mul = 1.0f - (1.0f / (240.0f + s_release * 48000.0f));
    const float mod_mul = 1.0f - (1.0f / (480.0f + s_decay * 48000.0f));
    const float idx = s_index * 2.2f;
    const float ratio_scale = 0.5f + floorf(s_ratio * 6.0f) * 0.5f;
    const float fb = s_feedback * 0.55f;
    const float det = s_detune * 0.012f;
    const int algo = s_algo;
    const float vol = s_vol;

    for (size_t i = 0; i < nframes; i++) {
        float ml = 0.0f, mr = 0.0f;
        for (int vi = 0; vi < FM8_VOICES; vi++) {
            fm8_voice_t *v = &s_voices[vi];
            if (!v->active) continue;

            if (v->gate) {
                v->env += atk_inc;
                if (v->env > 1.0f) v->env = 1.0f;
            } else {
                v->env *= rel_mul;
                if (v->env < 0.0005f) { v->active = false; continue; }
            }
            v->mod_env *= mod_mul;
            float mi = idx * (0.25f + 0.75f * v->mod_env);

            float op[FM8_OPS];
            for (int o = 0; o < FM8_OPS; o++) {
                float r = (o == 0 || o == 1) ? base_ratios[o] : (base_ratios[o] * ratio_scale);
                float d = 1.0f + ((o & 1) ? det : -det) * (float)(o + 1) * 0.25f;
                v->phase[o] += v->freq * r * d * inv_sr;
                if (v->phase[o] >= 1.0f) v->phase[o] -= floorf(v->phase[o]);
            }

            float o7 = fast_sin(v->phase[7] + v->fb_prev * fb);
            v->fb_prev = o7;
            float sl = 0.0f, sr = 0.0f;

            if (algo == 0) {
                /* Dual 4-Op Stack (Lush FM EPiano / Bell) */
                float o6 = fast_sin(v->phase[6] + o7 * mi);
                float o5 = fast_sin(v->phase[5] + o6 * mi);
                float o4 = fast_sin(v->phase[4] + o5 * mi);
                float o3 = fast_sin(v->phase[3] + o4 * mi * 0.6f);
                float o2 = fast_sin(v->phase[2] + o3 * mi);
                sl = fast_sin(v->phase[0] + o2 * mi);
                sr = fast_sin(v->phase[1] + o5 * mi);
            } else if (algo == 1) {
                /* 3-Mod -> Carrier + Parallel Warmth */
                float m1 = (fast_sin(v->phase[2]) + fast_sin(v->phase[3]) + o7) * (mi * 0.45f);
                float m2 = (fast_sin(v->phase[4]) + fast_sin(v->phase[5]) + fast_sin(v->phase[6])) * (mi * 0.45f);
                sl = fast_sin(v->phase[0] + m1);
                sr = fast_sin(v->phase[1] + m2);
            } else if (algo == 2) {
                /* Deep 8-Op Serial Chain (Metallic / Growl) */
                float acc = o7;
                for (int o = 6; o >= 0; o--) acc = fast_sin(v->phase[o] + acc * mi * 0.65f);
                sl = acc;
                sr = fast_sin(v->phase[1] + acc * mi * 0.3f);
            } else {
                /* Additive 8-Harmonic Organ / Choir */
                op[0] = fast_sin(v->phase[0]); op[1] = fast_sin(v->phase[1]);
                for (int o = 2; o < FM8_OPS; o++) op[o] = fast_sin(v->phase[o] + o7 * mi * 0.15f);
                sl = (op[0] + 0.6f * op[2] + 0.4f * op[4] + 0.25f * op[6]) * 0.5f;
                sr = (op[1] + 0.6f * op[3] + 0.4f * op[5] + 0.25f * op[7]) * 0.5f;
            }

            float g = v->env * v->vel * 0.35f;
            ml += sl * g;
            mr += sr * g;
        }
        out_l[i] = tanhf(ml * vol * 1.4f);
        out_r[i] = tanhf(mr * vol * 1.4f);
    }
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    switch (id) {
        case CTRL_ALGO:     s_algo = ((int)(v * 3.99f)) & 3; break;
        case CTRL_INDEX:    s_index = v; break;
        case CTRL_RATIO:    s_ratio = v; break;
        case CTRL_FEEDBACK: s_feedback = v; break;
        case CTRL_DETUNE:   s_detune = v; break;
        case CTRL_ATTACK:   s_attack = v; break;
        case CTRL_DECAY:    s_decay = v; break;
        case CTRL_RELEASE:  s_release = v; break;
        case CTRL_GAIN:     p4_audio_set_gain(1.0f + v * 4.0f); break;
        case CTRL_VOLUME:   s_vol = v; p4_audio_set_volume((uint8_t)(v * 100.0f)); break;
        default: break;
    }
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;

    if (p4_display_width() >= 1000) {
        if (p4_settings_handle_touch(ev, NULL)) return;
        if (ev->type == P4_TOUCH_DOWN) {
            /* Top bar: 4 Algo buttons + SETTINGS */
            for (int a = 0; a < 4; a++) {
                if (p4_touch_in_rect(ev, 210 + a * 218, 8, 206, 46)) {
                    p4_ctrl_set_value(CTRL_ALGO, (float)a / 3.0f, P4_CTRL_SRC_HARDWARE);
                    return;
                }
            }
            if (p4_touch_in_rect(ev, 1110, 8, 146, 46)) {
                p4_settings_open();
                return;
            }
        }
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            /* Left 8-Operator XY Performance Pad (x=24..724, y=76..696) -> INDEX x FEEDBACK */
            if (p4_touch_in_rect(ev, 24, 76, 700, 620)) {
                float nx = (float)(ev->x - 24) / 700.0f;
                float ny = 1.0f - (float)(ev->y - 76) / 620.0f;
                p4_ctrl_set_value(CTRL_INDEX, nx, P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(CTRL_FEEDBACK, ny, P4_CTRL_SRC_HARDWARE);
                return;
            }
            /* Right 8 Touch Sliders (x=748..1256, y=76 + i*77) */
            static const uint16_t sl_ids[8] = {
                CTRL_INDEX, CTRL_RATIO, CTRL_FEEDBACK, CTRL_DETUNE,
                CTRL_ATTACK, CTRL_DECAY, CTRL_RELEASE, CTRL_VOLUME
            };
            if (ev->x >= 748 && ev->x <= 1256 && ev->y >= 76 && ev->y <= 692) {
                int idx = (ev->y - 76) / 77;
                if (idx >= 0 && idx < 8) {
                    float nv = (float)(ev->x - 748) / 508.0f;
                    p4_ctrl_set_value(sl_ids[idx], nv, P4_CTRL_SRC_HARDWARE);
                }
            }
        }
        return;
    }

    if (ev->type == P4_TOUCH_MOVE || ev->type == P4_TOUCH_DOWN) {
        if (ev->y >= 30) {
            p4_ctrl_set_value(CTRL_INDEX, (float)ev->x / 239.0f, P4_CTRL_SRC_HARDWARE);
            p4_ctrl_set_value(CTRL_FEEDBACK, 1.0f - (float)(ev->y - 30) / 209.0f, P4_CTRL_SRC_HARDWARE);
        }
    } else if (ev->type == P4_TOUCH_TAP && ev->y < 30) {
        int next = (s_algo + 1) & 3;
        p4_ctrl_set_value(CTRL_ALGO, (float)next / 3.0f, P4_CTRL_SRC_HARDWARE);
    }
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    if (ev->type == P4_EVT_CC) p4_controls_handle_midi_cc((uint8_t)ev->id, ev->value);
}

static void draw_hd_btn(int x, int y, int w, int h, const char *txt, uint16_t bg, uint16_t fg, uint16_t brd)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, brd);
    int tw = (int)strlen(txt) * 12;
    p4_gfx_text(x + (w - tw) / 2, y + (h - 16) / 2, txt, fg, bg, 2);
}

static void draw_ui(void)
{
    static const char *algo_names[4] = { "DUAL-STACK", "3MOD+PAR", "8-SERIAL", "ADDITIVE" };
    uint16_t bg = p4_rgb565(8, 12, 22);
    uint16_t hdr = p4_rgb565(18, 26, 46);
    uint16_t pan2 = p4_rgb565(26, 38, 64);
    uint16_t brd = p4_rgb565(52, 74, 114);
    uint16_t cyan = p4_rgb565(56, 189, 248);
    uint16_t green = p4_rgb565(52, 211, 153);
    uint16_t amber = p4_rgb565(251, 191, 36);
    uint16_t red = p4_rgb565(244, 63, 94);
    uint16_t white = p4_rgb565(241, 245, 249);

    if (p4_display_width() >= 1000) {
        p4_settings_theme_t sth = {
            .synth_title = "P4-FM8", .bg = bg, .panel = hdr, .panel2 = pan2,
            .border = brd, .accent = green, .accent2 = amber,
            .text = white, .text_on_accent = bg, .muted = cyan, .danger = red, .on_panic = NULL,
        };
        if (p4_settings_is_open()) { p4_settings_draw(&sth); return; }

        p4_gfx_clear(bg);
        p4_gfx_fill_rect(0, 0, 1280, 62, hdr);
        p4_gfx_fill_rect(0, 61, 1280, 2, green);
        p4_gfx_text(20, 18, "P4-FM8", green, hdr, 3);

        for (int a = 0; a < 4; a++) {
            bool act = ((s_algo & 3) == a);
            draw_hd_btn(210 + a * 218, 8, 206, 46, algo_names[a],
                        act ? amber : pan2, act ? bg : white, act ? white : brd);
        }
        p4_settings_draw_button(1110, 8, 146, 46, &sth);

        /* Left: 8-Operator Block Diagram + XY Performance Pad (x=24..724, y=76..696) */
        const int gx = 24, gy = 76, gw = 700, gh = 620;
        p4_gfx_fill_rect(gx, gy, gw, gh, hdr);
        p4_gfx_rect(gx, gy, gw, gh, brd);
        p4_gfx_text(gx + 16, gy + 14, "8-OP FM MATRIX  (DRAG XY: INDEX x FEEDBACK)", amber, hdr, 2);

        /* XY crosshair behind operator tiles */
        int px = gx + 12 + (int)(s_index * (float)(gw - 24));
        int py = gy + gh - 12 - (int)(s_feedback * (float)(gh - 60));
        p4_gfx_vline(px, gy + 44, gh - 56, p4_rgb565(56, 84, 128));
        p4_gfx_hline(gx + 12, py, gw - 24, p4_rgb565(56, 84, 128));

        for (int o = 0; o < FM8_OPS; o++) {
            int bx = gx + 34 + (o % 4) * 166;
            int by = gy + 92 + (o / 4) * 260;
            uint16_t col = (o < 2) ? green : cyan;
            p4_gfx_fill_rect(bx, by, 134, 170, pan2);
            p4_gfx_rect(bx, by, 134, 170, col);
            p4_gfx_rect(bx + 1, by + 1, 132, 168, col);
            char lbl[8];
            snprintf(lbl, sizeof(lbl), "OP%d", o + 1);
            p4_gfx_text(bx + 40, by + 44, lbl, white, pan2, 3);
            p4_gfx_text(bx + 20, by + 106, (o < 2) ? "CARRIER" : (o == 7 ? "MOD+FB " : "MODULAT"), col, pan2, 2);
        }
        p4_gfx_fill_rect(px - 7, py - 7, 15, 15, amber);
        p4_gfx_rect(px - 8, py - 8, 17, 17, white);

        /* Right: 8 FM & Envelope Sliders */
        static const char *lbls[8] = { "MOD INDEX", "HARM RATIO", "OP8 FEEDBK", "ST DETUNE", "ATTACK", "MOD DECAY", "RELEASE", "MASTER VOL" };
        const float vals[8] = { s_index, s_ratio, s_feedback, s_detune, s_attack, s_decay, s_release, s_vol };
        const uint16_t cols[8] = { cyan, amber, red, cyan, green, green, green, amber };
        for (int i = 0; i < 8; i++) {
            int sy = 76 + i * 77;
            char vs[16];
            snprintf(vs, sizeof(vs), "%3d%%", (int)(vals[i] * 100.0f));
            p4_gfx_text(748, sy, lbls[i], white, bg, 2);
            p4_gfx_text(1256 - (int)strlen(vs) * 12, sy, vs, cols[i], bg, 2);
            p4_gfx_fill_rect(748, sy + 22, 508, 42, hdr);
            int fw = (int)(vals[i] * 504.0f);
            if (fw > 0) p4_gfx_fill_rect(750, sy + 24, fw, 38, cols[i]);
            p4_gfx_rect(748, sy + 22, 508, 42, brd);
        }
        return;
    }

    p4_gfx_fill_rect(0, 0, 240, 26, hdr);
    p4_gfx_text(8, 9, "P4-FM8", cyan, hdr, 1);
    p4_gfx_text(110, 9, algo_names[s_algo & 3], amber, hdr, 1);

    p4_gfx_fill_rect(0, 28, 240, 182, bg);
    /* Draw 8 operator blocks (2 rows of 4) */
    for (int o = 0; o < FM8_OPS; o++) {
        int bx = 14 + (o % 4) * 56;
        int by = 44 + (o / 4) * 68;
        uint16_t col = (o < 2) ? green : cyan;
        p4_gfx_fill_rect(bx, by, 44, 44, hdr);
        p4_gfx_rect(bx, by, 44, 44, col);
        char lbl[8];
        snprintf(lbl, sizeof(lbl), "OP%d", o + 1);
        p4_gfx_text(bx + 10, by + 18, lbl, white, hdr, 1);
    }

    /* Footer */
    p4_gfx_fill_rect(0, 212, 240, 28, hdr);
    char foot[40];
    snprintf(foot, sizeof(foot), "IDX:%2d%% FB:%2d%% DET:%2d%%",
             (int)(s_index * 100.0f), (int)(s_feedback * 100.0f), (int)(s_detune * 100.0f));
    p4_gfx_text(8, 222, foot, white, hdr, 1);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-FM8 8-Operator FM Synthesizer (Layer 1 SDK) ===");
    for (int i = 0; i < SIN_LEN; i++) {
        s_sin_lut[i] = sinf(2.0f * (float)M_PI * (float)i / (float)SIN_LEN);
    }

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-FM8",
        .subtitle = "48-OP POLYPHONIC FM",
        .version = "P4-1 LAYER 1 SDK",
        .theme = P4_SPLASH_FM8,
        .accent_col = p4_rgb565(52, 211, 153),
        .accent2_col = p4_rgb565(56, 189, 248),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-FM8 8-Op FM (Layer 1)", "layer1_fm8"));
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_ALGO,     .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FM Core",  .label = "Algo",     .def = 0.00f, .midi_cc = 70, .midi_note = -1 },
        { .id = CTRL_INDEX,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FM Core",  .label = "Index",    .def = 0.42f, .midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_RATIO,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FM Core",  .label = "Ratio",    .def = 0.35f, .midi_cc = 71, .midi_note = -1 },
        { .id = CTRL_FEEDBACK, .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FM Core",  .label = "Feedback", .def = 0.25f, .midi_cc = 1,  .midi_note = -1 },
        { .id = CTRL_DETUNE,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FM Core",  .label = "Detune",   .def = 0.12f, .midi_cc = 94, .midi_note = -1 },
        { .id = CTRL_ATTACK,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Envelope", .label = "Attack",   .def = 0.02f, .midi_cc = 73, .midi_note = -1 },
        { .id = CTRL_DECAY,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Envelope", .label = "Decay",    .def = 0.35f, .midi_cc = 75, .midi_note = -1 },
        { .id = CTRL_RELEASE,  .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Envelope", .label = "Release",  .def = 0.28f, .midi_cc = 72, .midi_note = -1 },
        { .id = CTRL_GAIN,     .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Master",   .label = "Gain",     .def = 0.35f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,   .type = P4_CTRL_FADER, .widget = P4_WIDGET_SLIDER, .group = "Master",   .label = "Master",   .def = 0.90f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) p4_ctrl_register(&ctrls[i]);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = 48000,
        .block_frames = 64,
        .volume_pct = 95,
        .enable_speaker_pa = true,
        .render_cb = fm8_render,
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
        vTaskDelay(pdMS_TO_TICKS(40));
        draw_ui();
        p4_display_present();
    }
}
