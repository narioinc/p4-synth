/*
 * P4-HERA106 — Vintage 6-Voice DCO + BBD Chorus Synthesizer
 *
 * Authentic hardware-matched visual design (ZERO neon!):
 *   - Matte slate blue-grey steel faceplate, iconic crimson-red
 *     and sky-blue horizontal accent bars, signature bright-yellow CHORUS I/II
 *     buttons, ivory/cream patch buttons, and vertical white-tipped sliders.
 *
 * Synthesis Engine (Core 1 @ 48 kHz, 6-voice polyphonic):
 *   - Ultra-tight Single DCO per voice: Simultaneous mixable Saw + PWM Pulse +
 *     -1 Oct Square Sub-Oscillator + White Noise
 *   - 4-Position Static HPF (0 = warm bass boost, 1..3 = progressively brighter cut)
 *   - 24 dB/oct Resonant OTA-style Low-Pass Filter (FREQ, RES, ENV, LFO)
 *   - Signature Dual-Mode Stereo BBD Chorus (OFF / I / II / I+II)
 *   - 8 Classic Factory Patches ("HERA PAD", "CHORUS BRASS", "SUB BASS", etc.)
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

static const char *TAG = "p4_hera106";

#define J106_VOICES  6
#define J106_SR      48000.0f
#define J106_PATCHES 8

enum {
    CTRL_LFO_RATE = 460,
    CTRL_PWM,
    CTRL_SUB,
    CTRL_NOISE,
    CTRL_HPF,
    CTRL_FREQ,
    CTRL_RES,
    CTRL_ENV_AMT,
    CTRL_ATTACK,
    CTRL_RELEASE,
    CTRL_SAW,
    CTRL_PULSE,
    CTRL_CHORUS_1,
    CTRL_CHORUS_2,
    CTRL_VOLUME,
};

typedef struct {
    const char *name;
    float p[10]; /* lfo_rate, pwm, sub, noise, hpf, freq, res, env, atk, rel */
    bool  saw, pulse, ch1, ch2;
} j106_patch_t;

static const j106_patch_t s_patches[J106_PATCHES] = {
    { "HERA PAD",     { 0.28f, 0.72f, 0.45f, 0.04f, 0.30f, 0.46f, 0.22f, 0.34f, 0.38f, 0.72f }, true,  true,  true,  false },
    { "CHORUS BRASS", { 0.22f, 0.35f, 0.38f, 0.02f, 0.35f, 0.38f, 0.28f, 0.68f, 0.06f, 0.30f }, true,  true,  false, true  },
    { "SUB BASS",     { 0.15f, 0.25f, 0.90f, 0.00f, 0.00f, 0.26f, 0.40f, 0.62f, 0.01f, 0.18f }, true,  true,  false, false },
    { "PLUCK ARP",    { 0.35f, 0.50f, 0.35f, 0.03f, 0.40f, 0.30f, 0.48f, 0.76f, 0.01f, 0.22f }, false, true,  true,  false },
    { "ORGAN 106",    { 0.55f, 0.40f, 0.65f, 0.00f, 0.50f, 0.64f, 0.16f, 0.15f, 0.01f, 0.14f }, false, true,  true,  true  },
    { "WARM STRINGS", { 0.30f, 0.80f, 0.30f, 0.05f, 0.45f, 0.54f, 0.18f, 0.28f, 0.45f, 0.76f }, true,  true,  false, true  },
    { "SYNTH FUNK",   { 0.42f, 0.62f, 0.55f, 0.02f, 0.25f, 0.28f, 0.62f, 0.82f, 0.01f, 0.18f }, true,  true,  true,  false },
    { "DREAM KEYS",   { 0.24f, 0.68f, 0.50f, 0.06f, 0.20f, 0.48f, 0.32f, 0.48f, 0.08f, 0.64f }, true,  true,  true,  true  },
};

typedef struct {
    bool  active;
    bool  gate;
    uint8_t note;
    float vel;
    float freq;
    float ph;
    float sub_ph;
    float env;
    float hpf_z;
    p4_moog_ladder_t vcf;
} j106_voice_t;

static j106_voice_t s_voices[J106_VOICES];
static p4_chorus_t  s_chorus;
static int          s_next_voice = 0;
static float        s_lfo_ph = 0.0f;
static uint32_t     s_rng = 0x2468ACE1u;

static volatile float s_p[10] = { 0.28f, 0.72f, 0.45f, 0.04f, 0.30f, 0.46f, 0.22f, 0.34f, 0.38f, 0.72f };
static volatile bool  s_saw   = true;
static volatile bool  s_pulse = true;
static volatile bool  s_ch1   = true;
static volatile bool  s_ch2   = false;
static volatile int   s_cur_patch = 0;
static volatile float s_vol   = 0.88f;
static volatile int   s_touch_note = -1;
static volatile bool  s_ui_dirty = true;

static const char *s_lbl[10] = {
    "LFO", "PWM", "SUB", "NOISE", "HPF", "FREQ", "RES", "ENV", "ATK", "REL"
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

static void update_chorus_mode(void)
{
    if (s_ch1 && s_ch2)      p4_chorus_set(&s_chorus, 1.45f, 5.2f, 0.70f); /* I+II lush ensemble */
    else if (s_ch2)          p4_chorus_set(&s_chorus, 0.85f, 4.6f, 0.58f); /* Chorus II deep */
    else if (s_ch1)          p4_chorus_set(&s_chorus, 0.48f, 3.4f, 0.48f); /* Chorus I classic */
    else                     p4_chorus_set(&s_chorus, 0.50f, 0.0f, 0.00f); /* OFF */
}

static void load_patch(int idx)
{
    if (idx < 0 || idx >= J106_PATCHES) return;
    s_cur_patch = idx;
    const j106_patch_t *pt = &s_patches[idx];
    for (int i = 0; i < 10; i++) s_p[i] = pt->p[i];
    s_saw = pt->saw; s_pulse = pt->pulse; s_ch1 = pt->ch1; s_ch2 = pt->ch2;
    update_chorus_mode();
    s_ui_dirty = true;
}

static void note_on(uint8_t note, float vel)
{
    int slot = -1;
    for (int i = 0; i < J106_VOICES; i++) {
        if (!s_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_next_voice;
        s_next_voice = (s_next_voice + 1) % J106_VOICES;
    }
    j106_voice_t *v = &s_voices[slot];
    if (!v->active || v->env < 0.01f) {
        p4_moog_init(&v->vcf, J106_SR);
        v->ph = 0.0f; v->sub_ph = 0.0f; v->env = 0.0f; v->hpf_z = 0.0f;
    }
    v->active = true;
    v->gate = true;
    v->note = note;
    v->vel = vel;
    v->freq = 440.0f * powf(2.0f, ((float)note - 69.0f) / 12.0f);
}

static void note_off(uint8_t note)
{
    for (int i = 0; i < J106_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].note == note) s_voices[i].gate = false;
    }
}

static void IRAM_ATTR j106_render(float *out_l, float *out_r, size_t nframes,
                                  const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *e = &events[i];
        if (e->type == P4_EVT_NOTE_ON && e->value > 0.0f) note_on((uint8_t)e->id, e->value);
        else if (e->type == P4_EVT_NOTE_OFF || (e->type == P4_EVT_NOTE_ON && e->value <= 0.0f)) note_off((uint8_t)e->id);
        else if (e->type == P4_EVT_CTRL_VALUE) {
            if (e->id >= CTRL_LFO_RATE && e->id <= CTRL_RELEASE) s_p[e->id - CTRL_LFO_RATE] = e->value;
            else if (e->id == CTRL_SAW)      s_saw = (e->value > 0.5f);
            else if (e->id == CTRL_PULSE)    s_pulse = (e->value > 0.5f);
            else if (e->id == CTRL_CHORUS_1) { s_ch1 = (e->value > 0.5f); update_chorus_mode(); }
            else if (e->id == CTRL_CHORUS_2) { s_ch2 = (e->value > 0.5f); update_chorus_mode(); }
            else if (e->id == CTRL_VOLUME)   s_vol = e->value;
        }
    }

    const float lfo_hz = 0.4f + s_p[0] * 7.5f;
    const float pwm_d  = s_p[1];
    const float sub_l  = s_p[2] * 0.65f;
    const float n_lvl  = s_p[3] * 0.30f;
    const float hpf_v  = s_p[4];
    const float cut0   = s_p[5];
    const float reso   = s_p[6];
    const float env_m  = s_p[7];
    const float atk_r  = 1.0f / (0.002f * J106_SR + s_p[8] * s_p[8] * 1.5f * J106_SR);
    const float rel_r  = 1.0f / (0.015f * J106_SR + s_p[9] * s_p[9] * 2.4f * J106_SR);
    const bool  en_saw = s_saw;
    const bool  en_pls = s_pulse;
    const float vol    = s_vol * 0.25f;

    s_lfo_ph += (lfo_hz * (float)nframes) / J106_SR;
    if (s_lfo_ph >= 1.0f) s_lfo_ph -= 1.0f;
    float lfo = sinf(s_lfo_ph * 6.2831853f);
    float pw  = 0.5f + lfo * pwm_d * 0.42f;
    float hpf_a = 0.992f - hpf_v * 0.25f;

    for (size_t i = 0; i < nframes; i++) { out_l[i] = 0.0f; out_r[i] = 0.0f; }

    for (int vi = 0; vi < J106_VOICES; vi++) {
        j106_voice_t *v = &s_voices[vi];
        if (!v->active) continue;

        float fc = 80.0f * powf(165.0f, fminf(1.0f, cut0 + env_m * v->env * 0.78f));
        p4_moog_set(&v->vcf, fc, reso * 0.92f, 1.30f);

        float dt = v->freq / J106_SR;
        if (dt > 0.45f) dt = 0.45f;
        float dt_sub = dt * 0.5f;

        for (size_t i = 0; i < nframes; i++) {
            if (v->gate) {
                v->env += atk_r; if (v->env > 1.0f) v->env = 1.0f;
            } else {
                v->env -= rel_r;
                if (v->env <= 0.0005f) { v->env = 0.0f; v->active = false; break; }
            }

            float osc = 0.0f;
            if (en_saw) osc += ((2.0f * v->ph - 1.0f) - polyblep(v->ph, dt)) * 0.55f;
            if (en_pls) osc += ((v->ph < pw ? 1.0f : -1.0f) + polyblep(v->ph, dt)
                                - polyblep(fmodf(v->ph + 1.0f - pw, 1.0f), dt)) * 0.50f;
            float sub = (v->sub_ph < 0.5f ? 1.0f : -1.0f) * sub_l;
            osc += sub + fast_noise() * n_lvl;

            v->ph += dt;         if (v->ph >= 1.0f) v->ph -= 1.0f;
            v->sub_ph += dt_sub; if (v->sub_ph >= 1.0f) v->sub_ph -= 1.0f;

            /* 4-pos HPF: hpf_v < 0.12 = iconic analog bass boost! */
            v->hpf_z = v->hpf_z * hpf_a + osc * (1.0f - hpf_a);
            float post_hpf = (hpf_v < 0.12f) ? (osc + v->hpf_z * 0.35f) : (osc - v->hpf_z);

            float flt = p4_moog_process(&v->vcf, post_hpf);
            float s = flt * v->env * v->vel * vol;
            out_l[i] += s;
            out_r[i] += s;
        }
    }

    if (s_ch1 || s_ch2) {
        p4_chorus_process_block(&s_chorus, out_l, out_r, nframes);
    }
}

/* ============================================================================
 * Authentic HERA-106 Hardware UI (Slate Blue-Grey, Crimson/Sky Stripes, Yellow Chorus)
 * ============================================================================ */
static void draw_j106_panel(void)
{
    const int W = (int)p4_display_width();
    const int H = (int)p4_display_height();
    const uint16_t C_SLATE   = p4_rgb565(44, 52, 64);
    const uint16_t C_SLATE2  = p4_rgb565(56, 66, 80);
    const uint16_t C_DARK    = p4_rgb565(24, 28, 34);
    const uint16_t C_CRIMSON = p4_rgb565(214, 48, 44);
    const uint16_t C_SKY     = p4_rgb565(54, 138, 214);
    const uint16_t C_YELLOW  = p4_rgb565(236, 198, 42);
    const uint16_t C_CREAM   = p4_rgb565(236, 232, 222);
    const uint16_t C_RED_LED = p4_rgb565(228, 38, 32);

    if (W < 800) {
        p4_gfx_fill_rect(0, 0, W, H, C_SLATE);
        p4_gfx_fill_rect(0, 0, W, 12, C_CRIMSON);
        p4_gfx_fill_rect(0, 12, W, 12, C_SKY);
        p4_gfx_text(8, 6, "HERA-106", C_CREAM, C_CRIMSON, 1);
        for (int i = 0; i < 8; i++) {
            int y = 32 + i * 24;
            p4_gfx_text(8, y + 4, s_lbl[i], C_CREAM, C_SLATE, 1);
            p4_gfx_fill_rect(64, y, 166, 16, C_DARK);
            p4_gfx_fill_rect(66, y + 2, (int)(s_p[i] * 162.0f), 12, (i < 4) ? C_SKY : C_CRIMSON);
        }
        p4_display_present();
        return;
    }

    p4_gfx_fill_rect(0, 0, 1280, 720, C_SLATE);
    p4_gfx_fill_rect(0, 0, 16, 720, C_DARK);
    p4_gfx_fill_rect(1264, 0, 16, 720, C_DARK);

    /* Iconic HERA-106 Crimson Red + Sky Blue Header Stripe */
    p4_gfx_fill_rect(16, 0, 1248, 76, C_DARK);
    p4_gfx_fill_rect(16, 68, 624, 6, C_CRIMSON);
    p4_gfx_fill_rect(640, 68, 624, 6, C_SKY);
    p4_gfx_text(34, 14, "HERA-106", C_CREAM, C_DARK, 4);
    p4_gfx_text(34, 50, "PROGRAMMABLE POLYPHONIC DCO SYNTHESIZER", C_SKY, C_DARK, 1);

    /* Classic Red 2-Digit Patch LED Display */
    p4_gfx_fill_rect(386, 12, 290, 48, p4_rgb565(32, 10, 10));
    p4_gfx_rect(386, 12, 290, 48, C_SLATE2);
    char pbuf[48];
    snprintf(pbuf, sizeof(pbuf), "1%d  %s", s_cur_patch + 1, s_patches[s_cur_patch].name);
    p4_gfx_text(402, 28, pbuf, C_RED_LED, p4_rgb565(32, 10, 10), 2);

    /* Waveform & Iconic Bright-Yellow CHORUS I / II Buttons */
    const char *sw_lbl[5] = { s_saw ? "SAW ON" : "SAW OFF", s_pulse ? "PLS ON" : "PLS OFF",
                              "CHORUS I", "CHORUS II", "REBOOT" };
    const bool  sw_on[5]  = { s_saw, s_pulse, s_ch1, s_ch2, false };
    for (int i = 0; i < 5; i++) {
        int bx = 690 + i * 112;
        bool is_ch = (i == 2 || i == 3);
        uint16_t bg = (i == 4) ? p4_rgb565(132, 34, 34) : (is_ch ? C_YELLOW : (sw_on[i] ? C_SKY : C_SLATE2));
        uint16_t fg = (is_ch || sw_on[i]) ? C_DARK : C_CREAM;
        p4_gfx_fill_rect(bx, 12, 104, 48, bg);
        p4_gfx_rect(bx, 12, 104, 48, C_CREAM);
        if (i < 4) p4_gfx_fill_rect(bx + 8, 18, 10, 10, sw_on[i] ? C_RED_LED : C_DARK);
        p4_gfx_text(bx + 10, 36, sw_lbl[i], fg, bg, 1);
    }

    /* Section Color Headers (LFO | DCO | HPF | VCF | ENV) */
    p4_gfx_fill_rect(28, 88, 484, 24, C_CRIMSON);
    p4_gfx_text(40, 94, "LFO / DCO OSCILLATOR", C_CREAM, C_CRIMSON, 2);
    p4_gfx_rect(28, 88, 484, 376, C_CREAM);

    p4_gfx_fill_rect(522, 88, 484, 24, C_SKY);
    p4_gfx_text(534, 94, "HPF / IR3109 VCF FILTER", C_DARK, C_SKY, 2);
    p4_gfx_rect(522, 88, 484, 376, C_CREAM);

    p4_gfx_fill_rect(1016, 88, 236, 24, C_SLATE2);
    p4_gfx_text(1028, 94, "ENV / VCA", C_CREAM, C_SLATE2, 2);
    p4_gfx_rect(1016, 88, 236, 376, C_CREAM);

    /* 10 Vertical White-Tipped Sliders (y = 130 .. 416) */
    for (int i = 0; i < 10; i++) {
        int sx = 44 + i * 119 + (i >= 4 ? 10 : 0) + (i >= 8 ? 10 : 0);
        int track_x = sx + 38;
        int track_y = 132;
        int track_h = 278;

        for (int t = 0; t <= 10; t++) {
            int ty = track_y + (t * track_h) / 10;
            int tw = (t % 5 == 0) ? 14 : 7;
            p4_gfx_hline(track_x - tw - 6, ty, tw, C_CREAM);
            p4_gfx_hline(track_x + 14,     ty, tw, C_CREAM);
        }
        p4_gfx_fill_rect(track_x, track_y, 8, track_h, C_DARK);
        int cap_y = track_y + track_h - 14 - (int)(s_p[i] * (float)(track_h - 28));
        p4_gfx_fill_rect(track_x - 16, cap_y - 12, 40, 24, C_DARK);
        p4_gfx_rect(track_x - 16, cap_y - 12, 40, 24, C_CREAM);
        p4_gfx_fill_rect(track_x - 14, cap_y - 2, 36, 5, C_CREAM);

        p4_gfx_text(sx + 10, 430, s_lbl[i], C_CREAM, C_SLATE, 2);
    }

    /* 8 Ivory/Cream Patch Memory Buttons (y = 480 .. 544) */
    for (int i = 0; i < 8; i++) {
        int px = 30 + i * 152;
        bool act = (i == s_cur_patch);
        uint16_t bg = act ? C_CRIMSON : C_CREAM;
        uint16_t fg = act ? C_CREAM : C_DARK;
        p4_gfx_fill_rect(px, 480, 142, 62, bg);
        p4_gfx_rect(px, 480, 142, 62, C_DARK);
        p4_gfx_fill_rect(px + 8, 488, 10, 10, act ? C_YELLOW : C_SLATE);
        char num[4]; snprintf(num, sizeof(num), "1%d", i + 1);
        p4_gfx_text(px + 26, 486, num, fg, bg, 2);
        p4_gfx_text(px + 8, 518, s_patches[i].name, fg, bg, 1);
    }

    /* Playable Touch Keyboard (y = 560 .. 708) */
    static const int white_notes[14] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71 };
    int kw = 86;
    for (int k = 0; k < 14; k++) {
        int kx = 38 + k * kw;
        bool down = (s_touch_note == white_notes[k]);
        p4_gfx_fill_rect(kx, 560, kw - 4, 146, down ? C_SKY : C_CREAM);
        p4_gfx_rect(kx, 560, kw - 4, 146, C_DARK);
    }
    static const int black_pos[10]   = { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
    static const int black_notes[10] = { 49, 51, 54, 56, 58, 61, 63, 66, 68, 70 };
    for (int b = 0; b < 10; b++) {
        int bx = 38 + black_pos[b] * kw + kw - 24;
        bool down = (s_touch_note == black_notes[b]);
        p4_gfx_fill_rect(bx, 560, 44, 86, down ? C_CRIMSON : C_DARK);
        p4_gfx_rect(bx, 560, 44, 86, C_SLATE2);
    }
    p4_display_present();
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 800) return;

    if (ev->type == P4_TOUCH_DOWN) {
        if (ev->y < 72 && ev->x >= 690) {
            int i = (ev->x - 690) / 112;
            if (i == 0) p4_ctrl_set_value(CTRL_SAW, s_saw ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 1) p4_ctrl_set_value(CTRL_PULSE, s_pulse ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 2) p4_ctrl_set_value(CTRL_CHORUS_1, s_ch1 ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 3) p4_ctrl_set_value(CTRL_CHORUS_2, s_ch2 ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 4) p4_ota_reboot();
            s_ui_dirty = true;
            return;
        }
        if (ev->y >= 478 && ev->y <= 546) {
            int idx = (ev->x - 30) / 152;
            if (idx >= 0 && idx < J106_PATCHES) {
                load_patch(idx);
                for (int i = 0; i < 10; i++) p4_ctrl_set_value((uint16_t)(CTRL_LFO_RATE + i), s_p[i], P4_CTRL_SRC_HARDWARE);
            }
            return;
        }
        if (ev->y >= 558) {
            static const int white_notes[14] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71 };
            int k = (ev->x - 38) / 86;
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
    if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) && ev->y >= 120 && ev->y <= 440) {
        int best = -1, best_d = 999;
        for (int i = 0; i < 10; i++) {
            int cx = 44 + i * 119 + (i >= 4 ? 10 : 0) + (i >= 8 ? 10 : 0) + 42;
            int d = abs(ev->x - cx);
            if (d < 56 && d < best_d) { best_d = d; best = i; }
        }
        if (best >= 0) {
            float v = 1.0f - (float)(ev->y - 132) / 278.0f;
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            p4_ctrl_set_value((uint16_t)(CTRL_LFO_RATE + best), v, P4_CTRL_SRC_HARDWARE);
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
    if (id >= CTRL_LFO_RATE && id <= CTRL_RELEASE) s_p[id - CTRL_LFO_RATE] = val;
    else if (id == CTRL_SAW)      s_saw = (val > 0.5f);
    else if (id == CTRL_PULSE)    s_pulse = (val > 0.5f);
    else if (id == CTRL_CHORUS_1) { s_ch1 = (val > 0.5f); update_chorus_mode(); }
    else if (id == CTRL_CHORUS_2) { s_ch2 = (val > 0.5f); update_chorus_mode(); }
    else if (id == CTRL_VOLUME)   s_vol = val;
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
    p4_chorus_init(&s_chorus, J106_SR);
    load_patch(0);

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t sp = {
        .title = "P4-HERA106",
        .subtitle = "6-VOICE DCO + BBD CHORUS SYNTH",
        .version = "VINTAGE SERIES - LAYER 1 SDK",
        .theme = P4_SPLASH_NOVA,
        .accent_col = p4_rgb565(214, 48, 44),
        .accent2_col = p4_rgb565(54, 138, 214),
        .duration_ms = 900,
    };
    p4_splash_show(&sp);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-HERA106 Vintage DCO Synth", "layer1_hera106"));
    for (int i = 0; i < 10; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(CTRL_LFO_RATE + i), .type = P4_CTRL_FADER, .widget = P4_WIDGET_SLIDER,
            .group = (i < 4) ? "DCO" : (i < 8 ? "VCF" : "ENV"), .label = s_lbl[i],
            .min = 0, .max = 100, .def = s_p[i], .midi_cc = (int16_t)(70 + i), .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 92, .enable_speaker_pa = true, .render_cb = j106_render,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    ESP_LOGI(TAG, "P4-HERA106 Vintage DCO Synth running!");
    while (1) {
        if (s_ui_dirty) {
            s_ui_dirty = false;
            draw_j106_panel();
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
