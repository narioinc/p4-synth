/*
 * P4-ORION — Vintage 8-Voice Wide-Stereo Analog Synthesizer
 *
 * Authentic hardware-matched visual design (ZERO neon!):
 *   - Matte jet-black steel faceplate, warm American walnut wood end-cheeks,
 *     signature horizontal pinstripe blue bars, crisp white technical
 *     silkscreen dividers, vintage red-orange LEDs, and silver-pointed rotary bars.
 *
 * Synthesis Engine (Core 1 @ 48 kHz, 8-voice polyphonic):
 *   - Dual CEM3340-style PolyBLEP VCOs (OSC 1 + OSC 2 + Detune + Hard Sync)
 *   - Per-Voice Analog Pan Spread (-0.8 .. +0.8) & VCO/VCF Thermal Drift
 *   - Switchable 2-Pole (12 dB SEM-style) / 4-Pole (24 dB Curtis) Resonant Low-Pass Filter
 *   - Unison Detune Mode + Dual ADSR Envelopes + Vibrato/PWM LFO
 *   - 8 Classic Factory Patches ("JUMP BRASS", "WIDE STRINGS", "UNISON LEAD", etc.)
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

static const char *TAG = "p4_orion";

#define OB_VOICES  8
#define OB_SR      48000.0f
#define OB_PATCHES 8

enum {
    CTRL_DETUNE = 420,
    CTRL_OSC_MIX,
    CTRL_PW,
    CTRL_CUTOFF,
    CTRL_RESO,
    CTRL_F_ENV,
    CTRL_F_DECAY,
    CTRL_A_ATK,
    CTRL_A_REL,
    CTRL_SPREAD,
    CTRL_POLE_24,
    CTRL_SYNC,
    CTRL_UNISON,
    CTRL_DRIFT,
    CTRL_VOLUME,
};

typedef struct {
    const char *name;
    float p[10]; /* detune, mix, pw, cut, reso, f_env, f_dec, a_atk, a_rel, spread */
    bool  pole24, sync, unison, drift;
} ob_patch_t;

static const ob_patch_t s_patches[OB_PATCHES] = {
    { "JUMP BRASS",   { 0.34f, 0.50f, 0.45f, 0.48f, 0.24f, 0.56f, 0.40f, 0.04f, 0.32f, 0.85f }, false, false, false, true },
    { "WIDE STRINGS", { 0.48f, 0.52f, 0.62f, 0.56f, 0.16f, 0.25f, 0.65f, 0.44f, 0.72f, 0.95f }, false, false, false, true },
    { "UNISON LEAD",  { 0.58f, 0.50f, 0.35f, 0.68f, 0.42f, 0.52f, 0.35f, 0.02f, 0.24f, 0.70f }, true,  false, true,  true },
    { "12DB SEM PAD", { 0.40f, 0.55f, 0.70f, 0.42f, 0.32f, 0.44f, 0.70f, 0.36f, 0.76f, 0.90f }, false, false, false, true },
    { "SYNC STAB",    { 0.65f, 0.42f, 0.28f, 0.74f, 0.48f, 0.64f, 0.22f, 0.01f, 0.20f, 0.60f }, true,  true,  false, true },
    { "SUB BASS",     { 0.18f, 0.62f, 0.20f, 0.26f, 0.38f, 0.66f, 0.28f, 0.01f, 0.18f, 0.25f }, true,  false, true,  false },
    { "ANALOG HORNS", { 0.30f, 0.48f, 0.52f, 0.38f, 0.28f, 0.58f, 0.48f, 0.16f, 0.42f, 0.80f }, false, false, false, true },
    { "VELVET POLY",  { 0.26f, 0.50f, 0.60f, 0.34f, 0.22f, 0.42f, 0.55f, 0.12f, 0.58f, 0.92f }, true,  false, false, true },
};

typedef struct {
    bool  active;
    bool  gate;
    uint8_t note;
    float vel;
    float freq;
    float ph1, ph2;
    float env_a, env_f;
    float pan_pos;
    float drift_cents;
    p4_moog_ladder_t vcf24;
    p4_cytomic_svf_t vcf12;
} ob_voice_t;

static ob_voice_t s_voices[OB_VOICES];
static int        s_next_voice = 0;

static volatile float s_p[10] = { 0.34f, 0.50f, 0.45f, 0.48f, 0.24f, 0.56f, 0.40f, 0.04f, 0.32f, 0.85f };
static volatile bool  s_pole24 = false;
static volatile bool  s_sync   = false;
static volatile bool  s_unison = false;
static volatile bool  s_drift  = true;
static volatile int   s_cur_patch = 0;
static volatile float s_vol    = 0.88f;
static volatile int   s_touch_note = -1;
static volatile bool  s_ui_dirty = true;

static const char *s_lbl[10] = {
    "DETUNE", "OSC MIX", "PULSE W", "CUTOFF", "RESO", "F-ENV", "F-DECAY", "ATTACK", "RELEASE", "SPREAD"
};

static inline float polyblep(float t, float dt)
{
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static void load_patch(int idx)
{
    if (idx < 0 || idx >= OB_PATCHES) return;
    s_cur_patch = idx;
    const ob_patch_t *pt = &s_patches[idx];
    for (int i = 0; i < 10; i++) s_p[i] = pt->p[i];
    s_pole24 = pt->pole24; s_sync = pt->sync; s_unison = pt->unison; s_drift = pt->drift;
    s_ui_dirty = true;
}

static void trigger_voice(int slot, uint8_t note, float vel, float extra_detune_semi)
{
    ob_voice_t *v = &s_voices[slot];
    if (!v->active || v->env_a < 0.01f) {
        p4_moog_init(&v->vcf24, OB_SR);
        p4_svf_init(&v->vcf12, OB_SR);
        v->ph1 = 0.0f; v->ph2 = 0.0f; v->env_a = 0.0f; v->env_f = 0.0f;
    }
    v->active = true;
    v->gate = true;
    v->note = note;
    v->vel = vel;
    v->freq = 440.0f * powf(2.0f, ((float)note - 69.0f + extra_detune_semi) / 12.0f);
    v->env_f = 1.0f;
}

static void note_on(uint8_t note, float vel)
{
    if (s_unison) {
        /* Stack 4 voices in wide stereo unison */
        static const float u_det[4] = { -0.14f, -0.05f, +0.05f, +0.14f };
        for (int i = 0; i < 4; i++) trigger_voice(i, note, vel * 0.6f, u_det[i] * (0.4f + s_p[0]));
        return;
    }
    int slot = -1;
    for (int i = 0; i < OB_VOICES; i++) {
        if (!s_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_next_voice;
        s_next_voice = (s_next_voice + 1) % OB_VOICES;
    }
    trigger_voice(slot, note, vel, 0.0f);
}

static void note_off(uint8_t note)
{
    for (int i = 0; i < OB_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].note == note) s_voices[i].gate = false;
    }
}

static void IRAM_ATTR orion_render(float *out_l, float *out_r, size_t nframes,
                                  const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *e = &events[i];
        if (e->type == P4_EVT_NOTE_ON && e->value > 0.0f) note_on((uint8_t)e->id, e->value);
        else if (e->type == P4_EVT_NOTE_OFF || (e->type == P4_EVT_NOTE_ON && e->value <= 0.0f)) note_off((uint8_t)e->id);
        else if (e->type == P4_EVT_CTRL_VALUE) {
            if (e->id >= CTRL_DETUNE && e->id <= CTRL_SPREAD) s_p[e->id - CTRL_DETUNE] = e->value;
            else if (e->id == CTRL_POLE_24) s_pole24 = (e->value > 0.5f);
            else if (e->id == CTRL_SYNC)    s_sync = (e->value > 0.5f);
            else if (e->id == CTRL_UNISON)  s_unison = (e->value > 0.5f);
            else if (e->id == CTRL_DRIFT)   s_drift = (e->value > 0.5f);
            else if (e->id == CTRL_VOLUME)  s_vol = e->value;
        }
    }

    const float det    = s_p[0];
    const float mix    = s_p[1];
    const float pw     = 0.12f + s_p[2] * 0.76f;
    const float cut0   = s_p[3];
    const float reso   = s_p[4];
    const float f_env  = s_p[5];
    const float f_dec  = 1.0f / (0.04f * OB_SR + s_p[6] * s_p[6] * 1.8f * OB_SR);
    const float a_atk  = 1.0f / (0.002f * OB_SR + s_p[7] * s_p[7] * 1.4f * OB_SR);
    const float a_rel  = 1.0f / (0.015f * OB_SR + s_p[8] * s_p[8] * 2.2f * OB_SR);
    const float spread = s_p[9];
    const bool  p24    = s_pole24;
    const bool  sync   = s_sync;
    const bool  drift  = s_drift;
    const float vol    = s_vol * 0.25f;

    for (size_t i = 0; i < nframes; i++) { out_l[i] = 0.0f; out_r[i] = 0.0f; }

    for (int vi = 0; vi < OB_VOICES; vi++) {
        ob_voice_t *v = &s_voices[vi];
        if (!v->active) continue;

        float d_mul = drift ? (1.0f + v->drift_cents * 0.00058f) : 1.0f;
        float dt1 = (v->freq * d_mul) / OB_SR;
        float dt2 = (v->freq * d_mul * (1.0f + det * 0.018f + (sync ? det * 0.9f : 0.0f))) / OB_SR;
        if (dt1 > 0.45f) dt1 = 0.45f;
        if (dt2 > 0.45f) dt2 = 0.45f;

        float fc = 85.0f * powf(155.0f, fminf(1.0f, cut0 + f_env * v->env_f * 0.75f));
        if (p24) p4_moog_set(&v->vcf24, fc, reso * 0.88f, 1.4f);
        else     p4_svf_set(&v->vcf12, fc, 0.72f + reso * 8.0f);

        float p = 0.5f + v->pan_pos * spread * 0.45f;
        float gl = cosf(p * 1.5707963f);
        float gr = sinf(p * 1.5707963f);

        for (size_t i = 0; i < nframes; i++) {
            if (v->gate) {
                v->env_a += a_atk; if (v->env_a > 1.0f) v->env_a = 1.0f;
                v->env_f -= f_dec; if (v->env_f < 0.22f) v->env_f = 0.22f;
            } else {
                v->env_a -= a_rel;
                v->env_f -= a_rel; if (v->env_f < 0.0f) v->env_f = 0.0f;
                if (v->env_a <= 0.0005f) { v->env_a = 0.0f; v->active = false; break; }
            }

            float saw1 = (2.0f * v->ph1 - 1.0f) - polyblep(v->ph1, dt1);
            float pls2 = (v->ph2 < pw ? 1.0f : -1.0f) + polyblep(v->ph2, dt2)
                         - polyblep(fmodf(v->ph2 + 1.0f - pw, 1.0f), dt2);
            float saw2 = (2.0f * v->ph2 - 1.0f) - polyblep(v->ph2, dt2);
            v->ph1 += dt1;
            if (v->ph1 >= 1.0f) { v->ph1 -= 1.0f; if (sync) v->ph2 = 0.0f; }
            v->ph2 += dt2;
            if (v->ph2 >= 1.0f) v->ph2 -= 1.0f;

            float osc = saw1 * (1.0f - mix * 0.45f) + (saw2 * 0.6f + pls2 * 0.4f) * (mix * 0.65f);
            float flt = p24 ? p4_moog_process(&v->vcf24, osc)
                            : p4_svf_process(&v->vcf12, osc, P4_SVF_LP);
            float s = flt * v->env_a * v->vel * vol;
            out_l[i] += s * gl;
            out_r[i] += s * gr;
        }
    }
}

/* ============================================================================
 * Authentic ORION-XA UI (Jet Black Steel, Blue Pinstripes, Walnut Cheeks)
 * ============================================================================ */
static void draw_orion_panel(void)
{
    const int W = (int)p4_display_width();
    const int H = (int)p4_display_height();
    const uint16_t C_BLACK   = p4_rgb565(18, 20, 24);
    const uint16_t C_STEEL   = p4_rgb565(30, 33, 38);
    const uint16_t C_OB_BLUE = p4_rgb565(42, 118, 198);
    const uint16_t C_WOOD1   = p4_rgb565(92, 52, 28);
    const uint16_t C_WOOD2   = p4_rgb565(68, 36, 18);
    const uint16_t C_IVORY   = p4_rgb565(236, 238, 242);
    const uint16_t C_RED_LED = p4_rgb565(224, 54, 34);

    if (W < 800) {
        p4_gfx_fill_rect(0, 0, W, H, C_BLACK);
        for (int y = 0; y < 24; y += 6) p4_gfx_fill_rect(0, y, W, 3, C_OB_BLUE);
        p4_gfx_text(8, 6, "P4-ORION", C_IVORY, C_BLACK, 1);
        for (int i = 0; i < 8; i++) {
            int y = 32 + i * 24;
            p4_gfx_text(6, y + 4, s_lbl[i], C_IVORY, C_BLACK, 1);
            p4_gfx_fill_rect(64, y, 168, 16, C_STEEL);
            p4_gfx_fill_rect(66, y + 2, (int)(s_p[i] * 164.0f), 12, C_OB_BLUE);
        }
        p4_display_present();
        return;
    }

    p4_gfx_fill_rect(0, 0, 1280, 720, C_BLACK);
    /* Walnut Wood Side Cheeks */
    p4_gfx_fill_rect(0, 0, 24, 720, C_WOOD1);
    p4_gfx_fill_rect(6, 0, 6, 720, C_WOOD2);
    p4_gfx_fill_rect(1256, 0, 24, 720, C_WOOD1);
    p4_gfx_fill_rect(1268, 0, 6, 720, C_WOOD2);

    /* Iconic Horizontal Blue Pinstripe Header */
    for (int y = 6; y <= 66; y += 10) {
        p4_gfx_fill_rect(24, y, 1232, 4, C_OB_BLUE);
    }
    p4_gfx_fill_rect(36, 8, 360, 62, C_BLACK);
    p4_gfx_text(48, 14, "ORION-XA", C_IVORY, C_BLACK, 4);
    p4_gfx_text(276, 28, "8-VOICE", C_OB_BLUE, C_BLACK, 2);
    p4_gfx_text(48, 52, "PROGRAMMABLE POLYPHONIC SYNTHESIZER", C_IVORY, C_BLACK, 1);

    /* Patch Readout */
    p4_gfx_fill_rect(420, 12, 290, 52, C_BLACK);
    p4_gfx_rect(420, 12, 290, 52, C_IVORY);
    char pbuf[48];
    snprintf(pbuf, sizeof(pbuf), "A%d %s", s_cur_patch + 1, s_patches[s_cur_patch].name);
    p4_gfx_text(434, 28, pbuf, C_RED_LED, C_BLACK, 2);

    /* Hardware Toggle Switches */
    const char *sw_lbl[5] = { s_pole24 ? "24DB 4P" : "12DB 2P", s_sync ? "SYNC ON" : "SYNC OFF",
                              s_unison ? "UNISON" : "POLY 8", s_drift ? "DRIFT ON" : "DRIFT 0", "REBOOT" };
    const bool  sw_on[5]  = { s_pole24, s_sync, s_unison, s_drift, false };
    for (int i = 0; i < 5; i++) {
        int bx = 724 + i * 104;
        uint16_t bg = (i == 4) ? p4_rgb565(120, 32, 28) : C_STEEL;
        p4_gfx_fill_rect(bx, 14, 98, 48, bg);
        p4_gfx_rect(bx, 14, 98, 48, sw_on[i] ? C_OB_BLUE : C_IVORY);
        if (i < 4) p4_gfx_fill_rect(bx + 8, 20, 8, 8, sw_on[i] ? C_RED_LED : C_BLACK);
        p4_gfx_text(bx + 10, 36, sw_lbl[i], C_IVORY, bg, 1);
    }

    /* 2 Rows x 5 Vintage Rotary-Style Parameter Modules framed by Blue Rules */
    for (int i = 0; i < 10; i++) {
        int col = i % 5;
        int row = i / 5;
        int x = 38 + col * 242;
        int y = 92 + row * 190;
        p4_gfx_fill_rect(x, y, 230, 176, C_STEEL);
        p4_gfx_rect(x, y, 230, 176, C_OB_BLUE);
        p4_gfx_fill_rect(x, y, 230, 26, C_OB_BLUE);
        p4_gfx_text(x + 12, y + 6, s_lbl[i], C_IVORY, C_OB_BLUE, 2);

        /* Vintage Black Knob Dial Representation + Touch Slider Bar */
        int cx = x + 115, cy = y + 86;
        p4_gfx_fill_rect(cx - 34, cy - 34, 68, 68, C_BLACK);
        p4_gfx_rect(cx - 34, cy - 34, 68, 68, C_IVORY);
        float ang = (-2.356f) + s_p[i] * 4.712f; /* -135 to +135 deg */
        int px = cx + (int)(sinf(ang) * 28.0f);
        int py = cy - (int)(cosf(ang) * 28.0f);
        p4_gfx_line(cx, cy, px, py, C_IVORY);
        p4_gfx_line(cx + 1, cy, px + 1, py, C_IVORY);

        /* Horizontal Value Scale Bar for Smooth Touch Dragging */
        p4_gfx_fill_rect(x + 16, y + 136, 198, 22, C_BLACK);
        p4_gfx_rect(x + 16, y + 136, 198, 22, C_IVORY);
        p4_gfx_fill_rect(x + 18, y + 138, (int)(s_p[i] * 194.0f), 18, C_OB_BLUE);
    }

    /* 8 Blue-Framed Program Buttons (y = 480 .. 544) */
    for (int i = 0; i < 8; i++) {
        int px = 38 + i * 151;
        bool act = (i == s_cur_patch);
        p4_gfx_fill_rect(px, 480, 142, 62, act ? C_OB_BLUE : C_STEEL);
        p4_gfx_rect(px, 480, 142, 62, C_IVORY);
        p4_gfx_fill_rect(px + 8, 488, 10, 10, act ? C_RED_LED : C_BLACK);
        char num[4]; snprintf(num, sizeof(num), "A%d", i + 1);
        p4_gfx_text(px + 26, 486, num, C_IVORY, act ? C_OB_BLUE : C_STEEL, 2);
        p4_gfx_text(px + 8, 518, s_patches[i].name, C_IVORY, act ? C_OB_BLUE : C_STEEL, 1);
    }

    /* Playable Touch Keyboard (y = 560 .. 708) */
    static const int white_notes[14] = { 48, 50, 52, 53, 55, 57, 59, 60, 62, 64, 65, 67, 69, 71 };
    int kw = 86;
    for (int k = 0; k < 14; k++) {
        int kx = 38 + k * kw;
        bool down = (s_touch_note == white_notes[k]);
        p4_gfx_fill_rect(kx, 560, kw - 4, 146, down ? C_OB_BLUE : C_IVORY);
        p4_gfx_rect(kx, 560, kw - 4, 146, C_BLACK);
    }
    static const int black_pos[10]   = { 0, 1, 3, 4, 5, 7, 8, 10, 11, 12 };
    static const int black_notes[10] = { 49, 51, 54, 56, 58, 61, 63, 66, 68, 70 };
    for (int b = 0; b < 10; b++) {
        int bx = 38 + black_pos[b] * kw + kw - 24;
        bool down = (s_touch_note == black_notes[b]);
        p4_gfx_fill_rect(bx, 560, 44, 86, down ? C_RED_LED : C_BLACK);
        p4_gfx_rect(bx, 560, 44, 86, C_OB_BLUE);
    }
    p4_display_present();
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 800) return;

    if (ev->type == P4_TOUCH_DOWN) {
        if (ev->y < 72 && ev->x >= 724) {
            int i = (ev->x - 724) / 104;
            if (i == 0) p4_ctrl_set_value(CTRL_POLE_24, s_pole24 ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 1) p4_ctrl_set_value(CTRL_SYNC, s_sync ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 2) p4_ctrl_set_value(CTRL_UNISON, s_unison ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 3) p4_ctrl_set_value(CTRL_DRIFT, s_drift ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 4) p4_ota_reboot();
            s_ui_dirty = true;
            return;
        }
        if (ev->y >= 478 && ev->y <= 546) {
            int idx = (ev->x - 38) / 151;
            if (idx >= 0 && idx < OB_PATCHES) {
                load_patch(idx);
                for (int i = 0; i < 10; i++) p4_ctrl_set_value((uint16_t)(CTRL_DETUNE + i), s_p[i], P4_CTRL_SRC_HARDWARE);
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
    if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) && ev->y >= 92 && ev->y <= 462) {
        int col = (ev->x - 38) / 242;
        int row = (ev->y - 92) / 190;
        if (col >= 0 && col < 5 && row >= 0 && row < 2) {
            int idx = row * 5 + col;
            int x0 = 38 + col * 242 + 16;
            float v = p4_touch_slider_norm(ev->x, (int16_t)x0, 198);
            p4_ctrl_set_value((uint16_t)(CTRL_DETUNE + idx), v, P4_CTRL_SRC_HARDWARE);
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
    if (id >= CTRL_DETUNE && id <= CTRL_SPREAD) s_p[id - CTRL_DETUNE] = val;
    else if (id == CTRL_POLE_24) s_pole24 = (val > 0.5f);
    else if (id == CTRL_SYNC)    s_sync = (val > 0.5f);
    else if (id == CTRL_UNISON)  s_unison = (val > 0.5f);
    else if (id == CTRL_DRIFT)   s_drift = (val > 0.5f);
    else if (id == CTRL_VOLUME)  s_vol = val;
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

    static const float pans[OB_VOICES]   = { -0.85f, 0.85f, -0.55f, 0.55f, -0.30f, 0.30f, -0.70f, 0.70f };
    static const float drifts[OB_VOICES] = { -7.5f, 6.0f, -4.0f, 8.5f, 3.0f, -6.5f, 5.0f, -3.5f };
    for (int i = 0; i < OB_VOICES; i++) {
        s_voices[i].pan_pos = pans[i];
        s_voices[i].drift_cents = drifts[i];
    }
    load_patch(0);

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t sp = {
        .title = "P4-ORION",
        .subtitle = "8-VOICE WIDE-STEREO ANALOG SYNTH",
        .version = "VINTAGE SERIES - LAYER 1 SDK",
        .theme = P4_SPLASH_NOVA,
        .accent_col = p4_rgb565(42, 118, 198),
        .accent2_col = p4_rgb565(224, 54, 34),
        .duration_ms = 900,
    };
    p4_splash_show(&sp);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-ORION Vintage Polysynth", "layer1_orion"));
    for (int i = 0; i < 10; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(CTRL_DETUNE + i), .type = P4_CTRL_POT, .widget = P4_WIDGET_KNOB,
            .group = (i < 3) ? "OSC" : (i < 7 ? "VCF" : "VCA"), .label = s_lbl[i],
            .min = 0, .max = 100, .def = s_p[i], .midi_cc = (int16_t)(70 + i), .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 92, .enable_speaker_pa = true, .render_cb = orion_render,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    ESP_LOGI(TAG, "P4-ORION Vintage Polysynth running!");
    while (1) {
        if (s_ui_dirty) {
            s_ui_dirty = false;
            draw_orion_panel();
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
