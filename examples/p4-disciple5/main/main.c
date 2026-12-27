/*
 * P4-DISCIPLE5 — Vintage 5-Voice Poly-Mod Analog Synthesizer
 *
 * Authentic hardware-matched visual design (ZERO neon!):
 *   - Rich American Black Walnut wood top/bottom/side frame, matte satin-black
 *     aluminum faceplate, crisp white boxed section rules, vintage
 *     red LED patch number display, and silver-capped fluted rotary knobs.
 *
 * Synthesis Engine (Core 1 @ 48 kHz, 5-voice polyphonic + Unison):
 *   - Dual PolyBLEP VCOs (OSC A Saw/Pulse + Hard Sync, OSC B Saw/Tri/Pulse + Fine) + White Noise
 *   - Signature POLY-MOD Matrix (FILT ENV & OSC B -> OSC A Freq / Filter Cutoff)
 *   - 4-Pole 24 dB/oct Resonant ZDF Ladder Filter with analog drive
 *   - VINTAGE Knob (per-voice Rev 2 / Rev 3 VCO pitch, VCF cutoff & envelope variance)
 *   - 8 Classic Factory Patches ("POLY-MOD BELL", "ORACLE BRASS", "REV2 STRINGS", etc.)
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
#include "p4synth/p4_ota.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_fx.h"

static const char *TAG = "p4_disciple5";

#define P5_VOICES  5
#define P5_SR      48000.0f
#define P5_PATCHES 8

enum {
    CTRL_PM_ENV = 440,
    CTRL_PM_OSCB,
    CTRL_DETUNE,
    CTRL_PW,
    CTRL_NOISE,
    CTRL_CUTOFF,
    CTRL_RESO,
    CTRL_F_ENV,
    CTRL_VINTAGE,
    CTRL_RELEASE,
    CTRL_SYNC,
    CTRL_UNISON,
    CTRL_PM_DST,
    CTRL_VOLUME,
};

typedef struct {
    const char *name;
    float p[10]; /* pm_env, pm_oscb, detune, pw, noise, cutoff, reso, f_env, vintage, release */
    bool  sync, unison, pm_to_vcf;
} p5_patch_t;

static const p5_patch_t s_patches[P5_PATCHES] = {
    { "POLY-MOD BELL", { 0.35f, 0.72f, 0.58f, 0.40f, 0.04f, 0.74f, 0.36f, 0.50f, 0.35f, 0.62f }, false, false, false },
    { "ORACLE BRASS",  { 0.08f, 0.00f, 0.28f, 0.45f, 0.02f, 0.40f, 0.28f, 0.68f, 0.45f, 0.34f }, false, false, true  },
    { "REV2 STRINGS",  { 0.00f, 0.10f, 0.36f, 0.62f, 0.05f, 0.52f, 0.18f, 0.32f, 0.65f, 0.72f }, false, false, true  },
    { "SYNC SCREAM",   { 0.62f, 0.15f, 0.70f, 0.30f, 0.06f, 0.78f, 0.52f, 0.58f, 0.30f, 0.24f }, true,  true,  false },
    { "WARM CLAV",     { 0.18f, 0.22f, 0.14f, 0.25f, 0.00f, 0.32f, 0.48f, 0.78f, 0.40f, 0.16f }, false, false, true  },
    { "VINTAGE PAD",   { 0.12f, 0.18f, 0.32f, 0.55f, 0.08f, 0.38f, 0.34f, 0.46f, 0.85f, 0.78f }, false, false, true  },
    { "UNISON BASS",   { 0.05f, 0.00f, 0.22f, 0.28f, 0.02f, 0.26f, 0.44f, 0.70f, 0.35f, 0.20f }, false, true,  true  },
    { "GLASS KEYS",    { 0.25f, 0.55f, 0.48f, 0.50f, 0.03f, 0.62f, 0.40f, 0.54f, 0.50f, 0.48f }, false, false, true  },
};

typedef struct {
    bool  active;
    bool  gate;
    uint8_t note;
    float vel;
    float freq;
    float ph_a, ph_b;
    float env_a, env_f;
    float v_pitch_off; /* Rev 2/3 per-voice calibration offset */
    float v_cut_off;
    p4_moog_ladder_t vcf;
} p5_voice_t;

static p5_voice_t s_voices[P5_VOICES];
static int        s_next_voice = 0;
static uint32_t   s_rng = 0x13579BDFu;

static volatile float s_p[10] = { 0.35f, 0.72f, 0.58f, 0.40f, 0.04f, 0.74f, 0.36f, 0.50f, 0.35f, 0.62f };
static volatile bool  s_sync      = false;
static volatile bool  s_unison    = false;
static volatile bool  s_pm_to_vcf = false;
static volatile int   s_cur_patch = 0;
static volatile float s_vol       = 0.88f;
static volatile int   s_touch_note = -1;
static volatile bool  s_ui_dirty  = true;

static const char *s_lbl[10] = {
    "PM ENV", "PM OSCB", "DETUNE", "PULSE W", "NOISE", "CUTOFF", "RESO", "F-ENV", "VINTAGE", "RELEASE"
};

static inline float polyblep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float fast_noise(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return ((float)(int32_t)s_rng) * (1.0f / 2147483648.0f);
}

static void load_patch(int idx)
{
    if (idx < 0 || idx >= P5_PATCHES) return;
    s_cur_patch = idx;
    const p5_patch_t *pt = &s_patches[idx];
    for (int i = 0; i < 10; i++) s_p[i] = pt->p[i];
    s_sync = pt->sync; s_unison = pt->unison; s_pm_to_vcf = pt->pm_to_vcf;
    s_ui_dirty = true;
}

static void trigger_voice(int slot, uint8_t note, float vel, float extra_semi)
{
    p5_voice_t *v = &s_voices[slot];
    if (!v->active || v->env_a < 0.01f) {
        p4_moog_init(&v->vcf, P5_SR);
        v->ph_a = 0.0f; v->ph_b = 0.0f; v->env_a = 0.0f; v->env_f = 0.0f;
    }
    v->active = true;
    v->gate = true;
    v->note = note;
    v->vel = vel;
    v->freq = 440.0f * powf(2.0f, ((float)note - 69.0f + extra_semi) / 12.0f);
    v->env_f = 1.0f;
}

static void note_on(uint8_t note, float vel)
{
    if (s_unison) {
        static const float ud[P5_VOICES] = { -0.16f, -0.08f, 0.0f, +0.08f, +0.16f };
        for (int i = 0; i < P5_VOICES; i++) trigger_voice(i, note, vel * 0.55f, ud[i] * (0.4f + s_p[2]));
        return;
    }
    int slot = -1;
    for (int i = 0; i < P5_VOICES; i++) {
        if (!s_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_next_voice;
        s_next_voice = (s_next_voice + 1) % P5_VOICES;
    }
    trigger_voice(slot, note, vel, 0.0f);
}

static void note_off(uint8_t note)
{
    for (int i = 0; i < P5_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].note == note) s_voices[i].gate = false;
    }
}

static void IRAM_ATTR p5_render(float *out_l, float *out_r, size_t nframes,
                                const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *e = &events[i];
        if (e->type == P4_EVT_NOTE_ON && e->value > 0.0f) note_on((uint8_t)e->id, e->value);
        else if (e->type == P4_EVT_NOTE_OFF || (e->type == P4_EVT_NOTE_ON && e->value <= 0.0f)) note_off((uint8_t)e->id);
        else if (e->type == P4_EVT_CTRL_VALUE) {
            if (e->id >= CTRL_PM_ENV && e->id <= CTRL_RELEASE) s_p[e->id - CTRL_PM_ENV] = e->value;
            else if (e->id == CTRL_SYNC)   s_sync = (e->value > 0.5f);
            else if (e->id == CTRL_UNISON) s_unison = (e->value > 0.5f);
            else if (e->id == CTRL_PM_DST) s_pm_to_vcf = (e->value > 0.5f);
            else if (e->id == CTRL_VOLUME) s_vol = e->value;
        }
    }

    const float pm_env  = s_p[0];
    const float pm_oscb = s_p[1];
    const float det     = s_p[2];
    const float pw      = 0.14f + s_p[3] * 0.72f;
    const float n_lvl   = s_p[4] * 0.35f;
    const float cut0    = s_p[5];
    const float reso    = s_p[6];
    const float f_env   = s_p[7];
    const float vint    = s_p[8];
    const float rel_r   = 1.0f / (0.015f * P5_SR + s_p[9] * s_p[9] * 2.2f * P5_SR);
    const float atk_r   = 1.0f / (0.004f * P5_SR + vint * 0.015f * P5_SR);
    const float f_dec   = 1.0f / (0.28f * P5_SR);
    const bool  sync    = s_sync;
    const bool  pm_vcf  = s_pm_to_vcf;
    const float vol     = s_vol * 0.28f;

    for (size_t i = 0; i < nframes; i++) { out_l[i] = 0.0f; out_r[i] = 0.0f; }

    for (int vi = 0; vi < P5_VOICES; vi++) {
        p5_voice_t *v = &s_voices[vi];
        if (!v->active) continue;

        float v_mul = 1.0f + v->v_pitch_off * vint * 0.008f;
        float base_dt_a = (v->freq * v_mul) / P5_SR;
        float dt_b = (v->freq * v_mul * (1.0f + det * 0.02f + (sync ? det * 0.75f : 0.0f))) / P5_SR;
        if (dt_b > 0.45f) dt_b = 0.45f;

        /* Control-rate 4-pole ladder update */
        float mod_cut = cut0 + f_env * v->env_f * 0.72f + v->v_cut_off * vint * 0.09f
                        + (pm_vcf ? pm_env * v->env_f * 0.45f : 0.0f);
        float fc = 75.0f * powf(160.0f, fmaxf(0.0f, fminf(1.0f, mod_cut)));
        p4_moog_set(&v->vcf, fc, reso * 0.90f, 1.55f);

        for (size_t i = 0; i < nframes; i++) {
            if (v->gate) {
                v->env_a += atk_r; if (v->env_a > 1.0f) v->env_a = 1.0f;
                v->env_f -= f_dec; if (v->env_f < 0.20f) v->env_f = 0.20f;
            } else {
                v->env_a -= rel_r;
                v->env_f -= rel_r; if (v->env_f < 0.0f) v->env_f = 0.0f;
                if (v->env_a <= 0.0005f) { v->env_a = 0.0f; v->active = false; break; }
            }

            /* OSC B (Saw + Triangle blend) */
            float saw_b = (2.0f * v->ph_b - 1.0f) - polyblep(v->ph_b, dt_b);
            float tri_b = 4.0f * fabsf(v->ph_b - 0.5f) - 1.0f;
            float osc_b = saw_b * 0.65f + tri_b * 0.35f;
            v->ph_b += dt_b;
            if (v->ph_b >= 1.0f) v->ph_b -= 1.0f;

            /* POLY-MOD -> OSC A Frequency */
            float pm_sig = pm_oscb * osc_b * 0.65f + (pm_vcf ? 0.0f : pm_env * v->env_f * 0.85f);
            float dt_a = base_dt_a * (1.0f + pm_sig);
            if (dt_a < 0.0001f) dt_a = 0.0001f;
            if (dt_a > 0.45f)   dt_a = 0.45f;

            float saw_a = (2.0f * v->ph_a - 1.0f) - polyblep(v->ph_a, dt_a);
            float pls_a = (v->ph_a < pw ? 1.0f : -1.0f) + polyblep(v->ph_a, dt_a)
                          - polyblep(fmodf(v->ph_a + 1.0f - pw, 1.0f), dt_a);
            v->ph_a += dt_a;
            if (v->ph_a >= 1.0f) {
                v->ph_a -= 1.0f;
                if (sync) v->ph_b = 0.0f;
            }

            float mix = (saw_a * 0.55f + pls_a * 0.45f) * 0.55f + osc_b * 0.45f + fast_noise() * n_lvl;
            float flt = p4_moog_process(&v->vcf, mix);
            float s = flt * v->env_a * v->vel * vol;
            out_l[i] += s;
            out_r[i] += s;
        }
    }
}

/* ============================================================================
 * Authentic DISCIPLE-5 Hardware UI (Walnut Wood Frame, Satin Black, Red 7-Seg, Silver Knobs)
 * ============================================================================ */
static void draw_p5_panel(void)
{
    const int W = (int)p4_display_width();
    const int H = (int)p4_display_height();
    const uint16_t C_WALNUT  = p4_rgb565(108, 62, 30);
    const uint16_t C_WALNUT2 = p4_rgb565(78, 42, 18);
    const uint16_t C_BLACK   = p4_rgb565(22, 22, 24);
    const uint16_t C_PANEL   = p4_rgb565(32, 32, 36);
    const uint16_t C_WHITE   = p4_rgb565(234, 232, 226);
    const uint16_t C_SILVER  = p4_rgb565(192, 192, 196);
    const uint16_t C_RUBY    = p4_rgb565(38, 10, 10);
    const uint16_t C_RED_LED = p4_rgb565(224, 38, 32);
    const uint16_t C_AMBER   = p4_rgb565(212, 148, 52);

    if (W < 800) {
        p4_gfx_fill_rect(0, 0, W, H, C_BLACK);
        p4_gfx_fill_rect(0, 0, W, 22, C_WALNUT);
        p4_gfx_text(8, 6, "DISCIPLE-5", C_WHITE, C_WALNUT, 1);
        for (int i = 0; i < 8; i++) {
            int y = 30 + i * 24;
            p4_gfx_text(6, y + 4, s_lbl[i], C_WHITE, C_BLACK, 1);
            p4_gfx_fill_rect(64, y, 168, 16, C_PANEL);
            p4_gfx_fill_rect(66, y + 2, (int)(s_p[i] * 164.0f), 12, C_RED_LED);
        }
        p4_display_present();
        return;
    }

    /* Full American Black Walnut Cabinet Frame */
    p4_gfx_fill_rect(0, 0, 1280, 720, C_WALNUT);
    p4_gfx_fill_rect(8, 0, 6, 720, C_WALNUT2);
    p4_gfx_fill_rect(1266, 0, 6, 720, C_WALNUT2);
    p4_gfx_fill_rect(26, 12, 1228, 696, C_BLACK);
    p4_gfx_rect(26, 12, 1228, 696, C_WALNUT2);

    /* DISCIPLE-5 Top Header */
    p4_gfx_text(44, 22, "DISCIPLE-5", C_WHITE, C_BLACK, 4);
    p4_gfx_text(44, 58, "5-VOICE POLY-MOD ANALOG SYNTHESIZER", C_SILVER, C_BLACK, 1);
    p4_gfx_hline(34, 74, 1212, C_WHITE);

    /* Classic Red LED Patch Display Window */
    p4_gfx_fill_rect(410, 20, 320, 48, C_RUBY);
    p4_gfx_rect(410, 20, 320, 48, C_SILVER);
    char pbuf[48];
    snprintf(pbuf, sizeof(pbuf), "1-%d  %s", s_cur_patch + 1, s_patches[s_cur_patch].name);
    p4_gfx_text(426, 36, pbuf, C_RED_LED, C_RUBY, 2);

    /* Rocker Switches: SYNC, UNISON, POLY-MOD DST, REBOOT */
    const char *sw_lbl[4] = { s_sync ? "SYNC ON" : "SYNC OFF", s_unison ? "UNISON" : "POLY 5",
                              s_pm_to_vcf ? "PM->VCF" : "PM->FRQ", "REBOOT" };
    const bool  sw_on[4]  = { s_sync, s_unison, s_pm_to_vcf, false };
    for (int i = 0; i < 4; i++) {
        int bx = 754 + i * 122;
        uint16_t bg = (i == 3) ? p4_rgb565(120, 30, 28) : C_PANEL;
        p4_gfx_fill_rect(bx, 20, 114, 46, bg);
        p4_gfx_rect(bx, 20, 114, 46, C_WHITE);
        if (i < 3) p4_gfx_fill_rect(bx + 8, 26, 8, 8, sw_on[i] ? C_RED_LED : C_BLACK);
        p4_gfx_text(bx + 12, 40, sw_lbl[i], C_WHITE, bg, 1);
    }

    /* Boxed Section Outlines */
    p4_gfx_rect(38, 88, 476, 376, C_WHITE);
    p4_gfx_fill_rect(50, 82, 110, 14, C_BLACK);
    p4_gfx_text(56, 84, "POLY-MOD", C_AMBER, C_BLACK, 1);

    p4_gfx_rect(524, 88, 718, 376, C_WHITE);
    p4_gfx_fill_rect(536, 82, 220, 14, C_BLACK);
    p4_gfx_text(542, 84, "OSC A/B - FILTER - VINTAGE", C_WHITE, C_BLACK, 1);

    /* 2 Rows x 5 Silver-Capped Fluted Knob Modules */
    for (int i = 0; i < 10; i++) {
        int col = i % 5;
        int row = i / 5;
        int x = 48 + col * 238;
        int y = 104 + row * 180;
        p4_gfx_fill_rect(x, y, 226, 168, C_PANEL);
        p4_gfx_rect(x, y, 226, 168, p4_rgb565(78, 78, 84));
        p4_gfx_text(x + 12, y + 10, s_lbl[i], C_WHITE, C_PANEL, 2);

        /* Fluted Black Knob with Bright Silver Center Cap & Pointer */
        int cx = x + 113, cy = y + 76;
        p4_gfx_fill_rect(cx - 32, cy - 32, 64, 64, C_BLACK);
        p4_gfx_rect(cx - 32, cy - 32, 64, 64, C_WHITE);
        p4_gfx_fill_rect(cx - 18, cy - 18, 36, 36, C_SILVER);
        float ang = (-2.356f) + s_p[i] * 4.712f;
        int px = cx + (int)(sinf(ang) * 28.0f);
        int py = cy - (int)(cosf(ang) * 28.0f);
        p4_gfx_line(cx, cy, px, py, C_BLACK);
        p4_gfx_line(cx + 1, cy, px + 1, py, C_RED_LED);

        /* Smooth Touch Bar */
        p4_gfx_fill_rect(x + 14, y + 128, 198, 24, C_BLACK);
        p4_gfx_rect(x + 14, y + 128, 198, 24, C_SILVER);
        p4_gfx_fill_rect(x + 16, y + 130, (int)(s_p[i] * 194.0f), 20, (i < 2) ? C_AMBER : C_RED_LED);
    }

    /* 8 Classic Program Select Buttons (y = 478 .. 542) */
    for (int i = 0; i < 8; i++) {
        int px = 42 + i * 150;
        bool act = (i == s_cur_patch);
        p4_gfx_fill_rect(px, 478, 142, 62, act ? C_RUBY : C_PANEL);
        p4_gfx_rect(px, 478, 142, 62, act ? C_RED_LED : C_SILVER);
        p4_gfx_fill_rect(px + 8, 486, 10, 10, act ? C_RED_LED : C_BLACK);
        char num[6]; snprintf(num, sizeof(num), "P%d", i + 1);
        p4_gfx_text(px + 26, 484, num, act ? C_RED_LED : C_WHITE, act ? C_RUBY : C_PANEL, 2);
        p4_gfx_text(px + 8, 516, s_patches[i].name, C_WHITE, act ? C_RUBY : C_PANEL, 1);
    }

    /* Playable Touch Keyboard (y = 556 .. 696) */
    static const int white_notes[14] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71 };
    int kw = 85;
    for (int k = 0; k < 14; k++) {
        int kx = 44 + k * kw;
        bool down = (s_touch_note == white_notes[k]);
        p4_gfx_fill_rect(kx, 556, kw - 4, 140, down ? C_AMBER : C_WHITE);
        p4_gfx_rect(kx, 556, kw - 4, 140, C_BLACK);
    }
    static const int black_pos[10]   = { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
    static const int black_notes[10] = { 49, 51, 54, 56, 58, 61, 63, 66, 68, 70 };
    for (int b = 0; b < 10; b++) {
        int bx = 44 + black_pos[b] * kw + kw - 24;
        bool down = (s_touch_note == black_notes[b]);
        p4_gfx_fill_rect(bx, 556, 44, 82, down ? C_RED_LED : C_BLACK);
        p4_gfx_rect(bx, 556, 44, 82, C_SILVER);
    }
    p4_display_present();
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 800) return;

    if (ev->type == P4_TOUCH_DOWN) {
        if (ev->y < 72 && ev->x >= 754) {
            int i = (ev->x - 754) / 122;
            if (i == 0) p4_ctrl_set_value(CTRL_SYNC, s_sync ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 1) p4_ctrl_set_value(CTRL_UNISON, s_unison ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 2) p4_ctrl_set_value(CTRL_PM_DST, s_pm_to_vcf ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 3) p4_ota_reboot();
            s_ui_dirty = true;
            return;
        }
        if (ev->y >= 476 && ev->y <= 544) {
            int idx = (ev->x - 42) / 150;
            if (idx >= 0 && idx < P5_PATCHES) {
                load_patch(idx);
                for (int i = 0; i < 10; i++) p4_ctrl_set_value((uint16_t)(CTRL_PM_ENV + i), s_p[i], P4_CTRL_SRC_HARDWARE);
            }
            return;
        }
        if (ev->y >= 554) {
            static const int white_notes[14] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71 };
            int k = (ev->x - 44) / 85;
            if (k >= 0 && k < 14) {
                if (s_touch_note >= 0) {
                    p4_event_t off = { .type = P4_EVT_NOTE_OFF, .id = (uint16_t)s_touch_note, .value = 0.0f };
                    p4_audio_post_event(&off);
                }
                s_touch_note = white_notes[k];
                p4_event_t on = { .type = P4_EVT_NOTE_ON, .id = (uint16_t)s_touch_note, .value = 0.85f };
                p4_audio_post_event(&on);
                s_ui_dirty = true;
            }
            return;
        }
    }
    if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) && ev->y >= 104 && ev->y <= 460) {
        int col = (ev->x - 48) / 238;
        int row = (ev->y - 104) / 180;
        if (col >= 0 && col < 5 && row >= 0 && row < 2) {
            int idx = row * 5 + col;
            int x0 = 48 + col * 238 + 14;
            float v = p4_touch_slider_norm(ev->x, (int16_t)x0, 198);
            p4_ctrl_set_value((uint16_t)(CTRL_PM_ENV + idx), v, P4_CTRL_SRC_HARDWARE);
            s_ui_dirty = true;
        }
    }
    if ((ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) && s_touch_note >= 0) {
        p4_event_t off = { .type = P4_EVT_NOTE_OFF, .id = (uint16_t)s_touch_note, .value = 0.0f };
        p4_audio_post_event(&off);
        s_touch_note = -1;
        s_ui_dirty = true;
    }
}

static void on_ctrl(uint16_t id, float val, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    if (id >= CTRL_PM_ENV && id <= CTRL_RELEASE) s_p[id - CTRL_PM_ENV] = val;
    else if (id == CTRL_SYNC)   s_sync = (val > 0.5f);
    else if (id == CTRL_UNISON) s_unison = (val > 0.5f);
    else if (id == CTRL_PM_DST) s_pm_to_vcf = (val > 0.5f);
    else if (id == CTRL_VOLUME) s_vol = val;
    s_ui_dirty = true;
    if (src != P4_CTRL_SRC_WEBUI) p4_sdio_link_send_ctrl(id, val);
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    if (ev->type == P4_EVT_CC) p4_controls_handle_midi_cc((uint8_t)ev->id, ev->value);
}

void app_main(void)
{
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    static const float vp[P5_VOICES] = { -1.0f, 0.7f, -0.35f, 1.1f, -0.6f };
    static const float vc[P5_VOICES] = {  0.6f, -0.8f, 0.3f, -0.5f, 0.9f };
    for (int i = 0; i < P5_VOICES; i++) {
        s_voices[i].v_pitch_off = vp[i];
        s_voices[i].v_cut_off = vc[i];
    }
    load_patch(0);

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t sp = {
        .title = "P4-DISCIPLE5",
        .subtitle = "5-VOICE POLY-MOD ANALOG SYNTH",
        .version = "VINTAGE SERIES - LAYER 1 SDK",
        .theme = P4_SPLASH_NOVA,
        .accent_col = p4_rgb565(224, 38, 32),
        .accent2_col = p4_rgb565(212, 148, 52),
        .duration_ms = 900,
    };
    p4_splash_show(&sp);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-DISCIPLE5 Vintage Polysynth", "layer1_disciple5"));
    for (int i = 0; i < 10; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(CTRL_PM_ENV + i), .type = P4_CTRL_POT, .widget = P4_WIDGET_KNOB,
            .group = (i < 2) ? "POLY-MOD" : (i < 5 ? "OSC" : "VCF"), .label = s_lbl[i],
            .min = 0, .max = 100, .def = s_p[i], .midi_cc = (int16_t)(70 + i), .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 92, .enable_speaker_pa = true, .render_cb = p5_render,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    ESP_LOGI(TAG, "P4-DISCIPLE5 Vintage Polysynth running!");
    while (1) {
        if (s_ui_dirty) {
            s_ui_dirty = false;
            draw_p5_panel();
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
