/*
 * P4-Granular — Layer 1 Reference Synth (PSRAM 16-Grain Cloud & Ambient Pad)
 *
 * Showcases the P4-1 Synth Layer 1 SDK on Waveshare ESP32-P4-WIFI6-DEV-KIT:
 *   - 32 MB PSRAM grain source buffer (loads microSD /sdcard/samples WAV or generates
 *     a lush harmonic wavetable cloud if no SD card/WAV is present)
 *   - 16 simultaneous Hann-windowed stereo grains on Core 1 (48 kHz, 64-frame DMA)
 *   - Interactive 240x240 grain-cloud visualizer + p4_touch XY grain scrubber
 *   - Unified Web UI + USB-MIDI + Multi-Slot OTA Launcher (p4_ota)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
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
#include "p4synth/p4_sdcard.h"

static const char *TAG = "p4_granular";

#define MAX_GRAINS       16
#define DEFAULT_BUF_LEN  (48000 * 4) /* 4 seconds @ 48 kHz in 32 MB PSRAM */
#define HANN_LEN         256
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum {
    CTRL_POS = 0,
    CTRL_SIZE,
    CTRL_DENSITY,
    CTRL_SPRAY,
    CTRL_PITCH,
    CTRL_CUTOFF,
    CTRL_REVERB,
    CTRL_HOLD,
    CTRL_GAIN,
    CTRL_VOLUME,
};

typedef struct {
    bool   active;
    float  pos;
    float  inc;
    float  age;
    float  len;
    float  pan_l;
    float  pan_r;
    float  gain;
} grain_t;

static float *s_src_buf = NULL;
static uint32_t s_src_len = 0;
static float s_hann[HANN_LEN];
static grain_t s_grains[MAX_GRAINS];

/* Parameters (0..1 normalized) */
static volatile float s_pos     = 0.25f;
static volatile float s_size    = 0.35f;
static volatile float s_density = 0.55f;
static volatile float s_spray   = 0.18f;
static volatile float s_pitch   = 0.50f; /* 0.5 = 1.0x (-12..+12 st) */
static volatile float s_cutoff  = 0.78f;
static volatile float s_reverb  = 0.45f;
static volatile bool  s_hold    = false;
static volatile float s_vol     = 0.95f;

/* Polyphonic pitch tracking (last held note sets cloud transposition) */
static volatile int   s_held_notes = 0;
static volatile float s_note_ratio = 1.0f;
static volatile float s_env_gate   = 0.0f;

/* Simple stereo Schroeder/comb reverb in PSRAM */
#define REV_L_LEN 2411
#define REV_R_LEN 2909
static float *s_rev_l = NULL;
static float *s_rev_r = NULL;
static uint32_t s_rev_idx_l = 0, s_rev_idx_r = 0;
static float s_lp_l = 0.0f, s_lp_r = 0.0f;
static float s_spawn_acc = 0.0f;
static uint32_t s_rng = 0x12345678u;

static inline float rand_f(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) * (1.0f / 16777216.0f);
}

static void build_default_cloud_buffer(void)
{
    s_src_buf = (float *)heap_caps_malloc(DEFAULT_BUF_LEN * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_src_buf) return;
    s_src_len = DEFAULT_BUF_LEN;

    /* Synthesize a 4-second evolving harmonic chord pad (Cmaj9 -> Fmaj7) */
    static const float freqs[6] = { 130.81f, 196.00f, 246.94f, 293.66f, 329.63f, 392.00f };
    for (uint32_t i = 0; i < s_src_len; i++) {
        float t = (float)i / 48000.0f;
        float morph = 0.5f + 0.5f * sinf(2.0f * (float)M_PI * 0.25f * t);
        float s = 0.0f;
        for (int h = 0; h < 6; h++) {
            float f = freqs[h] * (1.0f + 0.002f * sinf(2.0f * (float)M_PI * (0.3f + 0.1f * h) * t));
            float w = (h < 3) ? (1.0f - 0.35f * morph) : (0.35f + 0.65f * morph);
            s += w * sinf(2.0f * (float)M_PI * f * t);
        }
        s_src_buf[i] = tanhf(s * 0.55f);
    }
}

static void try_load_sd_grain_sample(void)
{
    p4_wav_sample_t wav = {0};
    if (p4_sd_scan_wav_dir("/sdcard/samples", &wav, 1, 6 * 1024 * 1024) > 0 &&
        wav.loaded && wav.pcm && wav.num_frames > 1024) {
        if (s_src_buf) free(s_src_buf);
        s_src_buf = wav.pcm;
        s_src_len = wav.num_frames;
        ESP_LOGI(TAG, "Loaded SD grain source '%s' (%lu frames)", wav.name, (unsigned long)s_src_len);
    }
}

static void spawn_grain(void)
{
    if (!s_src_buf || s_src_len < 256) return;
    int slot = -1;
    for (int i = 0; i < MAX_GRAINS; i++) {
        if (!s_grains[i].active) { slot = i; break; }
    }
    if (slot < 0) return;

    float semi = (s_pitch - 0.5f) * 24.0f;
    float ratio = s_note_ratio * powf(2.0f, semi / 12.0f);
    float len_frames = 960.0f + s_size * 14400.0f; /* 20 ms .. 320 ms */
    float jitter = (rand_f() - 0.5f) * s_spray * (float)s_src_len * 0.4f;
    float start = s_pos * (float)(s_src_len - 1) + jitter;
    while (start < 0.0f) start += (float)s_src_len;
    while (start >= (float)s_src_len) start -= (float)s_src_len;

    float pan = 0.2f + 0.6f * rand_f();
    s_grains[slot] = (grain_t){
        .active = true,
        .pos = start,
        .inc = ratio,
        .age = 0.0f,
        .len = len_frames,
        .pan_l = cosf(pan * (float)M_PI * 0.5f),
        .pan_r = sinf(pan * (float)M_PI * 0.5f),
        .gain = 0.65f,
    };
}

static void IRAM_ATTR granular_render(float *out_l, float *out_r, size_t nframes,
                                      const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t e = 0; e < num_events; e++) {
        if (events[e].type == P4_EVT_NOTE_ON) {
            s_held_notes++;
            s_note_ratio = powf(2.0f, ((float)events[e].id - 60.0f) / 12.0f);
            spawn_grain(); /* Instant attack on key press */
        } else if (events[e].type == P4_EVT_NOTE_OFF) {
            if (s_held_notes > 0) s_held_notes--;
        }
    }

    bool spawning = (s_hold || s_held_notes > 0);
    float grains_per_sec = 4.0f + s_density * 44.0f;
    float spawn_period = 48000.0f / grains_per_sec;
    float lp_a = 0.04f + s_cutoff * s_cutoff * 0.90f;
    float rev_mix = s_reverb * 0.60f;
    float vol = s_vol;

    for (size_t i = 0; i < nframes; i++) {
        if (spawning) {
            s_spawn_acc += 1.0f;
            if (s_spawn_acc >= spawn_period) {
                s_spawn_acc -= spawn_period;
                spawn_grain();
            }
        }

        float mix_l = 0.0f, mix_r = 0.0f;
        for (int g = 0; g < MAX_GRAINS; g++) {
            grain_t *gr = &s_grains[g];
            if (!gr->active) continue;

            uint32_t wi = (uint32_t)((gr->age / gr->len) * (float)(HANN_LEN - 1));
            if (wi >= HANN_LEN) wi = HANN_LEN - 1;
            float w = s_hann[wi];

            uint32_t p0 = (uint32_t)gr->pos;
            if (p0 >= s_src_len) p0 %= s_src_len;
            uint32_t p1 = (p0 + 1u < s_src_len) ? (p0 + 1u) : 0u;
            float frac = gr->pos - floorf(gr->pos);
            float samp = (s_src_buf[p0] + frac * (s_src_buf[p1] - s_src_buf[p0])) * w * gr->gain;

            mix_l += samp * gr->pan_l;
            mix_r += samp * gr->pan_r;

            gr->pos += gr->inc;
            if (gr->pos >= (float)s_src_len) gr->pos -= (float)s_src_len;
            gr->age += 1.0f;
            if (gr->age >= gr->len) gr->active = false;
        }

        /* Active grains finish their natural Hann fade-out & ring through reverb! */
        s_lp_l += lp_a * (mix_l - s_lp_l);
        s_lp_r += lp_a * (mix_r - s_lp_r);

        /* Stereo feedback reverb */
        float dl = s_rev_l ? s_rev_l[s_rev_idx_l] : 0.0f;
        float dr = s_rev_r ? s_rev_r[s_rev_idx_r] : 0.0f;
        if (s_rev_l) {
            s_rev_l[s_rev_idx_l] = tanhf(s_lp_l + dr * 0.72f);
            if (++s_rev_idx_l >= REV_L_LEN) s_rev_idx_l = 0;
        }
        if (s_rev_r) {
            s_rev_r[s_rev_idx_r] = tanhf(s_lp_r + dl * 0.72f);
            if (++s_rev_idx_r >= REV_R_LEN) s_rev_idx_r = 0;
        }

        out_l[i] = tanhf((s_lp_l * (1.0f - rev_mix) + dl * rev_mix) * vol * 1.8f);
        out_r[i] = tanhf((s_lp_r * (1.0f - rev_mix) + dr * rev_mix) * vol * 1.8f);
    }
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    switch (id) {
        case CTRL_POS:     s_pos = v; break;
        case CTRL_SIZE:    s_size = v; break;
        case CTRL_DENSITY: s_density = v; break;
        case CTRL_SPRAY:   s_spray = v; break;
        case CTRL_PITCH:   s_pitch = v; break;
        case CTRL_CUTOFF:  s_cutoff = v; break;
        case CTRL_REVERB:  s_reverb = v; break;
        case CTRL_HOLD:    s_hold = (v > 0.5f); p4_ctrl_set_led(CTRL_HOLD, s_hold ? 255 : 0); break;
        case CTRL_GAIN:    p4_audio_set_gain(1.0f + v * 4.0f); break;
        case CTRL_VOLUME:  s_vol = v; p4_audio_set_volume((uint8_t)(v * 100.0f)); break;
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
            if (p4_touch_in_rect(ev, 870, 8, 220, 46)) {
                p4_ctrl_set_value(CTRL_HOLD, s_hold ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
                return;
            }
            if (p4_touch_in_rect(ev, 1110, 8, 146, 46)) {
                p4_settings_open();
                return;
            }
        }
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            /* Left Grain Cloud XY Canvas (x=24..770, y=76..696) -> POS x DENSITY */
            if (p4_touch_in_rect(ev, 24, 76, 746, 620)) {
                float nx = (float)(ev->x - 24) / 746.0f;
                float ny = 1.0f - (float)(ev->y - 76) / 620.0f;
                p4_ctrl_set_value(CTRL_POS, nx, P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(CTRL_DENSITY, ny, P4_CTRL_SRC_HARDWARE);
                return;
            }
            /* Right 7 Touch Sliders (x=796..1256, y=82 + i*88) */
            static const uint16_t sl_ids[7] = {
                CTRL_SIZE, CTRL_SPRAY, CTRL_PITCH, CTRL_CUTOFF, CTRL_REVERB, CTRL_GAIN, CTRL_VOLUME
            };
            if (ev->x >= 796 && ev->x <= 1256 && ev->y >= 76 && ev->y <= 696) {
                int idx = (ev->y - 76) / 88;
                if (idx >= 0 && idx < 7) {
                    float nv = (float)(ev->x - 796) / 460.0f;
                    p4_ctrl_set_value(sl_ids[idx], nv, P4_CTRL_SRC_HARDWARE);
                }
            }
        }
        return;
    }

    if (ev->type == P4_TOUCH_MOVE || ev->type == P4_TOUCH_DOWN) {
        if (ev->y >= 30 && ev->y <= 210) {
            float nx = (float)ev->x / 239.0f;
            float ny = 1.0f - (float)(ev->y - 30) / 180.0f;
            p4_ctrl_set_value(CTRL_POS, nx, P4_CTRL_SRC_HARDWARE);
            p4_ctrl_set_value(CTRL_DENSITY, ny, P4_CTRL_SRC_HARDWARE);
        }
    } else if (ev->type == P4_TOUCH_TAP && ev->y < 30) {
        p4_ctrl_set_value(CTRL_HOLD, s_hold ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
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
    uint16_t bg = p4_rgb565(6, 10, 20);
    uint16_t hdr = p4_rgb565(15, 23, 42);
    uint16_t pan2 = p4_rgb565(24, 36, 62);
    uint16_t brd = p4_rgb565(46, 68, 108);
    uint16_t cyan = p4_rgb565(56, 189, 248);
    uint16_t violet = p4_rgb565(167, 139, 250);
    uint16_t green = p4_rgb565(52, 211, 153);
    uint16_t amber = p4_rgb565(251, 191, 36);
    uint16_t red = p4_rgb565(244, 63, 94);
    uint16_t white = p4_rgb565(241, 245, 249);

    if (p4_display_width() >= 1000) {
        p4_settings_theme_t sth = {
            .synth_title = "P4-GRANULAR", .bg = bg, .panel = hdr, .panel2 = pan2,
            .border = brd, .accent = violet, .accent2 = amber,
            .text = white, .text_on_accent = bg, .muted = cyan, .danger = red, .on_panic = NULL,
        };
        if (p4_settings_is_open()) { p4_settings_draw(&sth); return; }

        p4_gfx_clear(bg);
        p4_gfx_fill_rect(0, 0, 1280, 62, hdr);
        p4_gfx_fill_rect(0, 61, 1280, 2, violet);
        p4_gfx_text(20, 18, "P4-GRANULAR", violet, hdr, 3);

        int active_cnt = 0;
        for (int g = 0; g < MAX_GRAINS; g++) if (s_grains[g].active) active_cnt++;
        char hdr_st[48];
        snprintf(hdr_st, sizeof(hdr_st), "GRAINS %02d/16   POS %2d%%   DEN %2d%%",
                 active_cnt, (int)(s_pos * 100.0f), (int)(s_density * 100.0f));
        p4_gfx_text(340, 22, hdr_st, cyan, hdr, 2);

        draw_hd_btn(870, 8, 220, 46, s_hold ? "HOLD: DRONE ON" : "HOLD: OFF",
                    s_hold ? amber : pan2, s_hold ? bg : white, s_hold ? white : amber);
        p4_settings_draw_button(1110, 8, 146, 46, &sth);

        /* Left: Giant 746x620 Grain Cloud XY Scrubber Canvas */
        const int cx = 24, cy = 76, cw = 746, ch = 620;
        p4_gfx_fill_rect(cx, cy, cw, ch, hdr);
        p4_gfx_rect(cx, cy, cw, ch, brd);
        p4_gfx_text(cx + 14, cy + 12, "GRAIN CLOUD XY  (DRAG: X=POS, Y=DENSITY)", amber, hdr, 2);

        if (s_src_buf && s_src_len > (uint32_t)(cw - 16)) {
            uint32_t step = s_src_len / (uint32_t)(cw - 16);
            int mid = cy + ch / 2;
            for (int x = 0; x < cw - 16; x++) {
                float v = s_src_buf[(uint32_t)x * step];
                int bh = (int)(fabsf(v) * 230.0f);
                if (bh > 230) bh = 230;
                p4_gfx_vline(cx + 8 + x, mid - bh, bh * 2 + 1, p4_rgb565(28, 56, 94));
            }
        }
        int px = cx + 8 + (int)(s_pos * (float)(cw - 16));
        int py = cy + ch - 8 - (int)(s_density * (float)(ch - 48));
        p4_gfx_fill_rect(px - 1, cy + 40, 3, ch - 48, cyan);
        p4_gfx_hline(cx + 8, py, cw - 16, p4_rgb565(48, 72, 112));

        for (int g = 0; g < MAX_GRAINS; g++) {
            if (!s_grains[g].active) continue;
            int gx = cx + 8 + (int)((s_grains[g].pos / (float)s_src_len) * (float)(cw - 16));
            int gy = cy + 48 + (int)(s_grains[g].pan_r * (float)(ch - 72));
            p4_gfx_fill_rect(gx - 6, gy - 6, 13, 13, (g & 1) ? violet : amber);
            p4_gfx_rect(gx - 6, gy - 6, 13, 13, white);
        }

        /* Right: 7 Touch Sliders */
        static const char *lbls[7] = { "GRAIN SIZE", "SPRAY JITTER", "PITCH SHIFT", "LP CUTOFF", "STEREO REVERB", "GAIN BOOST", "MASTER VOL" };
        const float vals[7] = { s_size, s_spray, s_pitch, s_cutoff, s_reverb, p4_ctrl_get_value(CTRL_GAIN), s_vol };
        const uint16_t cols[7] = { cyan, violet, amber, cyan, green, amber, green };
        for (int i = 0; i < 7; i++) {
            int sy = 80 + i * 88;
            char vs[20];
            if (i == 0)      snprintf(vs, sizeof(vs), "%3d MS", 20 + (int)(vals[i] * 300.0f));
            else if (i == 2) snprintf(vs, sizeof(vs), "%+3d ST", (int)((vals[i] - 0.5f) * 24.0f));
            else             snprintf(vs, sizeof(vs), "%3d%%", (int)(vals[i] * 100.0f));
            p4_gfx_text(796, sy, lbls[i], white, bg, 2);
            p4_gfx_text(1256 - (int)strlen(vs) * 12, sy, vs, cols[i], bg, 2);
            p4_gfx_fill_rect(796, sy + 24, 460, 48, hdr);
            int fw = (int)(vals[i] * 456.0f);
            if (fw > 0) p4_gfx_fill_rect(798, sy + 26, fw, 44, cols[i]);
            p4_gfx_rect(796, sy + 24, 460, 48, brd);
        }
        return;
    }

    p4_gfx_fill_rect(0, 0, 240, 26, hdr);
    p4_gfx_text(8, 9, "P4-GRANULAR", cyan, hdr, 1);
    p4_gfx_text(165, 9, s_hold ? "HOLD:ON " : "HOLD:OFF", s_hold ? amber : white, hdr, 1);

    /* Grain cloud canvas */
    p4_gfx_fill_rect(0, 28, 240, 182, bg);
    p4_gfx_rect(4, 32, 232, 174, p4_rgb565(30, 41, 59));

    /* Draw waveform preview from PSRAM buffer */
    if (s_src_buf && s_src_len > 224) {
        uint32_t step = s_src_len / 224;
        for (int x = 0; x < 224; x++) {
            float v = s_src_buf[(uint32_t)x * step];
            int h = (int)(fabsf(v) * 60.0f);
            if (h > 60) h = 60;
            p4_gfx_vline(8 + x, 118 - h, h * 2 + 1, p4_rgb565(30, 58, 95));
        }
    }

    /* Draw playhead & active grains */
    int px = 8 + (int)(s_pos * 222.0f);
    p4_gfx_vline(px, 36, 166, cyan);

    int active_cnt = 0;
    for (int g = 0; g < MAX_GRAINS; g++) {
        if (!s_grains[g].active) continue;
        active_cnt++;
        int gx = 8 + (int)((s_grains[g].pos / (float)s_src_len) * 222.0f);
        int gy = 48 + (int)(s_grains[g].pan_r * 136.0f);
        p4_gfx_fill_rect(gx - 2, gy - 2, 5, 5, violet);
    }

    /* Footer */
    p4_gfx_fill_rect(0, 212, 240, 28, hdr);
    char foot[40];
    snprintf(foot, sizeof(foot), "GRAINS:%02d POS:%2d%% DEN:%2d%%",
             active_cnt, (int)(s_pos * 100.0f), (int)(s_density * 100.0f));
    p4_gfx_text(8, 222, foot, white, hdr, 1);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-Granular Reference Synth (Layer 1 SDK) ===");
    for (int i = 0; i < HANN_LEN; i++) {
        s_hann[i] = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * (float)i / (float)(HANN_LEN - 1)));
    }

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-GRANULAR",
        .subtitle = "16-GRAIN PSRAM CLOUD",
        .version = "P4-1 LAYER 1 SDK",
        .theme = P4_SPLASH_GRANULAR,
        .accent_col = p4_rgb565(167, 139, 250),
        .accent2_col = p4_rgb565(56, 189, 248),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    s_rev_l = (float *)heap_caps_calloc(REV_L_LEN, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_rev_r = (float *)heap_caps_calloc(REV_R_LEN, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    build_default_cloud_buffer();
    p4_sd_init();
    try_load_sd_grain_sample();

    ESP_ERROR_CHECK(p4_controls_init("P4-Granular Cloud (Layer 1)", "layer1_granular"));
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_POS,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud",  .label = "Pos",     .def = 0.25f, .midi_cc = 1,  .midi_note = -1 },
        { .id = CTRL_SIZE,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud",  .label = "Size",    .def = 0.35f, .midi_cc = 72, .midi_note = -1 },
        { .id = CTRL_DENSITY, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud",  .label = "Density", .def = 0.55f, .midi_cc = 73, .midi_note = -1 },
        { .id = CTRL_SPRAY,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud",  .label = "Spray",   .def = 0.18f, .midi_cc = 75, .midi_note = -1 },
        { .id = CTRL_PITCH,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Tone",   .label = "Pitch",   .def = 0.50f, .midi_cc = 70, .midi_note = -1 },
        { .id = CTRL_CUTOFF,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Tone",   .label = "Cutoff",  .def = 0.78f, .midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_REVERB,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Tone",   .label = "Reverb",  .def = 0.45f, .midi_cc = 91, .midi_note = -1 },
        { .id = CTRL_HOLD,    .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "Perf",   .label = "HOLD",    .def = 0.0f,  .toggle = true, .midi_cc = 64, .midi_note = -1 },
        { .id = CTRL_GAIN,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Perf",   .label = "Gain",    .def = 0.35f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,  .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Perf",   .label = "Master",  .def = 0.95f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) p4_ctrl_register(&ctrls[i]);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = 48000,
        .block_frames = 64,
        .volume_pct = 98,
        .enable_speaker_pa = true,
        .render_cb = granular_render,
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
        vTaskDelay(pdMS_TO_TICKS(35));
        draw_ui();
        p4_display_present();
    }
}
