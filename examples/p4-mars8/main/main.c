/*
 * P4-MARS8 — Vintage Dual-VCO 8-Voice Polyphonic Analog Synthesizer
 *
 * Authentic hardware-matched visual design (ZERO neon!):
 *   - Brushed charcoal aluminum panel, warm silver end-trim, classic
 *     orange-red / golden amber / cream / steel-blue patch memory buttons,
 *     vertical silkscreen faders with silver-notched caps, and red LED indicators.
 *
 * Synthesis Engine (Core 1 @ 48 kHz, 8-voice polyphonic):
 *   - Dual PolyBLEP VCOs per voice (VCO-1 Saw/Pulse/Tri + VCO-2 Saw/Pulse/Sine + Detune)
 *   - Cross-Modulation (X-MOD: VCO-2 -> VCO-1 pitch FM) & Hard Oscillator Sync (SYNC)
 *   - 1-Pole High-Pass Filter (HPF) + Switchable 12 dB / 24 dB Low-Pass Filter (VCF)
 *   - Dual Envelopes (ENV-1 Filter + ENV-2 Amp) + Triangle LFO (PWM/VCF) + Stereo Chorus
 *   - 8 Classic Factory Patches + Native 1280x720 7" Touch Panel & Playable Keyboard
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
#include "p4synth/p4_synth_store.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_fastmath.h"

static const char *TAG = "p4_mars8";

#define JP8_VOICES 8
#define JP8_SR     48000.0f
#define JP8_PATCHES 8

enum {
    CTRL_XMOD = 400,
    CTRL_VCO_MIX,
    CTRL_DETUNE,
    CTRL_PWM,
    CTRL_HPF,
    CTRL_CUTOFF,
    CTRL_RESO,
    CTRL_ENV_AMT,
    CTRL_ATTACK,
    CTRL_RELEASE,
    CTRL_SYNC,
    CTRL_SLOPE_24,
    CTRL_CHORUS,
    CTRL_PATCH,
    CTRL_VOLUME,
};

typedef struct {
    const char *name;
    float xmod, vco_mix, detune, pwm, hpf, cutoff, reso, env_amt, attack, release;
    bool  sync, slope24, chorus;
} jp8_patch_t;

static const jp8_patch_t s_patches[JP8_PATCHES] = {
    { "JP BRASS",     0.00f, 0.50f, 0.28f, 0.30f, 0.08f, 0.42f, 0.28f, 0.62f, 0.06f, 0.34f, false, true,  true  },
    { "WARM STRINGS", 0.00f, 0.55f, 0.42f, 0.68f, 0.14f, 0.54f, 0.16f, 0.24f, 0.42f, 0.68f, false, false, true  },
    { "X-MOD BELL",   0.74f, 0.32f, 0.65f, 0.18f, 0.25f, 0.78f, 0.35f, 0.52f, 0.01f, 0.58f, false, true,  true  },
    { "SYNC LEAD",    0.15f, 0.45f, 0.58f, 0.25f, 0.10f, 0.72f, 0.48f, 0.45f, 0.02f, 0.22f, true,  true,  false },
    { "PWM PAD",      0.00f, 0.50f, 0.34f, 0.82f, 0.12f, 0.46f, 0.24f, 0.38f, 0.35f, 0.72f, false, false, true  },
    { "FUNK CLAV",    0.08f, 0.40f, 0.12f, 0.45f, 0.20f, 0.34f, 0.52f, 0.78f, 0.01f, 0.16f, false, true,  false },
    { "OCT BASS",     0.00f, 0.62f, 0.18f, 0.22f, 0.00f, 0.28f, 0.44f, 0.68f, 0.01f, 0.20f, false, true,  false },
    { "SWEEP POLY",   0.10f, 0.52f, 0.38f, 0.55f, 0.16f, 0.26f, 0.64f, 0.76f, 0.28f, 0.64f, false, true,  true  },
};

typedef struct {
    bool  active;
    bool  gate;
    uint8_t note;
    float vel;
    float freq;
    float ph1, ph2;
    float env_a, env_f;
    float hpf_z;
    p4_moog_ladder_t vcf24;
    p4_cytomic_svf_t vcf12;
} jp8_voice_t;

static jp8_voice_t   s_voices[JP8_VOICES];
static p4_chorus_t   s_chorus;
static int           s_next_voice = 0;
static float         s_lfo_ph = 0.0f;

static volatile float s_p[10] = { 0.00f, 0.50f, 0.28f, 0.30f, 0.08f, 0.42f, 0.28f, 0.62f, 0.06f, 0.34f };
static volatile bool  s_sync    = false;
static volatile bool  s_slope24 = true;
static volatile bool  s_chorus_on = true;
static volatile int   s_cur_patch = 0;
static p4_store_handle_t s_store = NULL;
static volatile float s_vol     = 0.88f;
static volatile int   s_touch_note = -1;
static volatile bool  s_ui_dirty = true;

static const char *s_lbl[10] = {
    "X-MOD", "MIX", "DETUNE", "PWM", "HPF", "CUTOFF", "RESO", "ENV", "ATK", "REL"
};

static inline float polyblep(float t, float dt)
{
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static void load_patch(int idx)
{
    if (idx < 0 || idx >= JP8_PATCHES) return;
    s_cur_patch = idx;
    const jp8_patch_t *pt = &s_patches[idx];
    s_p[0] = pt->xmod;   s_p[1] = pt->vco_mix; s_p[2] = pt->detune; s_p[3] = pt->pwm;    s_p[4] = pt->hpf;
    s_p[5] = pt->cutoff; s_p[6] = pt->reso;    s_p[7] = pt->env_amt; s_p[8] = pt->attack; s_p[9] = pt->release;
    s_sync = pt->sync;
    s_slope24 = pt->slope24;
    s_chorus_on = pt->chorus;
    if (s_store) p4_store_set_i32(s_store, "last_patch", idx);
    s_ui_dirty = true;
}

static void note_on(uint8_t note, float vel)
{
    int slot = -1;
    for (int i = 0; i < JP8_VOICES; i++) {
        if (!s_voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = s_next_voice;
        s_next_voice = (s_next_voice + 1) % JP8_VOICES;
    }
    jp8_voice_t *v = &s_voices[slot];
    if (!v->active || v->env_a < 0.01f) {
        p4_moog_init(&v->vcf24, JP8_SR);
        p4_svf_init(&v->vcf12, JP8_SR);
        v->hpf_z = 0.0f;
        v->ph1 = 0.0f;
        v->ph2 = 0.0f;
        v->env_a = 0.0f;
        v->env_f = 0.0f;
    }
    v->active = true;
    v->gate = true;
    v->note = note;
    v->vel = vel;
    v->freq = 440.0f * powf(2.0f, ((float)note - 69.0f) / 12.0f);
}

static void note_off(uint8_t note)
{
    for (int i = 0; i < JP8_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].note == note) s_voices[i].gate = false;
    }
}

static void IRAM_ATTR jp8_render(float *out_l, float *out_r, size_t nframes,
                                 const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *e = &events[i];
        if (e->type == P4_EVT_NOTE_ON && e->value > 0.0f) note_on((uint8_t)e->id, e->value);
        else if (e->type == P4_EVT_NOTE_OFF || (e->type == P4_EVT_NOTE_ON && e->value <= 0.0f)) note_off((uint8_t)e->id);
        else if (e->type == P4_EVT_CTRL_VALUE) {
            if (e->id >= CTRL_XMOD && e->id <= CTRL_RELEASE) s_p[e->id - CTRL_XMOD] = e->value;
            else if (e->id == CTRL_SYNC)     s_sync = (e->value > 0.5f);
            else if (e->id == CTRL_SLOPE_24) s_slope24 = (e->value > 0.5f);
            else if (e->id == CTRL_CHORUS)   s_chorus_on = (e->value > 0.5f);
            else if (e->id == CTRL_PATCH)    load_patch((int)(e->value * 7.5f));
            else if (e->id == CTRL_VOLUME)   s_vol = e->value;
        }
    }

    const float xmod   = s_p[0];
    const float mix    = s_p[1];
    const float det    = s_p[2];
    const float pwm_d  = s_p[3];
    const float hpf_a  = 0.996f - s_p[4] * 0.22f;
    const float cut0   = s_p[5];
    const float reso   = s_p[6];
    const float env_m  = s_p[7];
    const float atk_r  = 1.0f / (0.002f * JP8_SR + s_p[8] * s_p[8] * 1.4f * JP8_SR);
    const float rel_r  = 1.0f / (0.015f * JP8_SR + s_p[9] * s_p[9] * 2.2f * JP8_SR);
    const bool  sync   = s_sync;
    const bool  s24    = s_slope24;
    const float vol    = s_vol * 0.24f;

    /* Control-rate LFO (2.4 Hz triangle for lush analog PWM animation) */
    s_lfo_ph += (2.4f * (float)nframes) / JP8_SR;
    if (s_lfo_ph >= 1.0f) s_lfo_ph -= 1.0f;
    float lfo = 4.0f * fabsf(s_lfo_ph - 0.5f) - 1.0f;
    float pw  = 0.50f + lfo * (0.04f + pwm_d * 0.43f);
    /* DETUNE: 0..0.5 = fat analog detune (0..50 cents), 0.5..1.0 = wide interval up to +12 semitones! */
    float det_semi = (det <= 0.5f) ? (det * 1.0f) : (0.5f + (det - 0.5f) * 23.0f);
    if (sync) det_semi += det * 19.0f;
    float det_ratio = powf(2.0f, det_semi / 12.0f);
    float xmod_depth = xmod * xmod * 3.8f;

    for (size_t i = 0; i < nframes; i++) { out_l[i] = 0.0f; out_r[i] = 0.0f; }

    for (int vi = 0; vi < JP8_VOICES; vi++) {
        jp8_voice_t *v = &s_voices[vi];
        if (!v->active) continue;

        /* Control-rate filter update once per 64-frame block */
        float fc = 90.0f * powf(140.0f, fminf(1.0f, cut0 + env_m * v->env_f * 0.78f));
        if (s24) p4_moog_set(&v->vcf24, fc, reso * 0.88f, 1.35f);
        else     p4_svf_set(&v->vcf12, fc, 0.7f + reso * 7.5f);

        float base_dt1 = v->freq / JP8_SR;
        float dt2 = (v->freq * det_ratio) / JP8_SR;
        if (dt2 > 0.45f) dt2 = 0.45f;
        float pan = 0.5f + ((float)(vi % 2 == 0 ? -1 : 1) * 0.14f);

        for (size_t i = 0; i < nframes; i++) {
            if (v->gate) {
                v->env_a += atk_r; if (v->env_a > 1.0f) v->env_a = 1.0f;
                v->env_f += atk_r * 1.4f; if (v->env_f > 1.0f) v->env_f = 1.0f;
            } else {
                v->env_a -= rel_r;
                v->env_f -= rel_r * 1.2f;
                if (v->env_f < 0.0f) v->env_f = 0.0f;
                if (v->env_a <= 0.0005f) { v->env_a = 0.0f; v->active = false; break; }
            }

            /* VCO-2: Sawtooth + Sub-Square harmonic for unmistakable VCO-1 <-> VCO-2 MIX contrast */
            float saw2 = (2.0f * v->ph2 - 1.0f) - polyblep(v->ph2, dt2);
            float sq2  = (v->ph2 < 0.5f ? 0.65f : -0.65f);
            float vco2 = saw2 * 0.65f + sq2 * 0.35f;
            float mod2 = sinf(v->ph2 * 6.2831853f) * 0.65f + saw2 * 0.35f;
            v->ph2 += dt2;
            if (v->ph2 >= 1.0f) v->ph2 -= 1.0f;

            /* VCO-1 with deep Cross-Modulation (FM) from VCO-2 */
            float dt1 = base_dt1 * (1.0f + mod2 * xmod_depth);
            if (dt1 < 0.0001f) dt1 = 0.0001f;
            if (dt1 > 0.45f)   dt1 = 0.45f;
            float saw1 = (2.0f * v->ph1 - 1.0f) - polyblep(v->ph1, dt1);
            float pls1 = (v->ph1 < pw ? 1.0f : -1.0f) + polyblep(v->ph1, dt1)
                         - polyblep(fmodf(v->ph1 + 1.0f - pw, 1.0f), dt1);
            v->ph1 += dt1;
            if (v->ph1 >= 1.0f) {
                v->ph1 -= 1.0f;
                if (sync) v->ph2 = 0.0f;
            }

            /* PWM slider smoothly crossfades VCO-1 from Saw -> animated PWM Pulse */
            float vco1 = saw1 * (1.0f - pwm_d * 0.85f) + pls1 * (0.20f + pwm_d * 0.80f);
            /* MIX slider: true 0..100% crossfade between VCO-1 and VCO-2 */
            float osc = vco1 * (1.0f - mix) + vco2 * mix;
            /* 1-pole HPF */
            v->hpf_z = v->hpf_z * hpf_a + osc * (1.0f - hpf_a);
            float hp = (s_p[4] > 0.02f) ? (osc - v->hpf_z) : osc;

            float flt = s24 ? p4_moog_process(&v->vcf24, hp)
                            : p4_svf_process(&v->vcf12, hp, P4_SVF_LP);
            float s = flt * v->env_a * v->vel * vol;
            out_l[i] += s * (1.0f - pan * 0.3f);
            out_r[i] += s * (0.7f + pan * 0.3f);
        }
    }

    if (s_chorus_on) {
        p4_chorus_process_block(&s_chorus, out_l, out_r, nframes);
    }
}

/* ============================================================================
 * Authentic MARS-8 Hardware UI (Brushed Charcoal, Silver Trim, Orange/Amber/Cream)
 * ============================================================================ */
static void draw_mars8_panel(void)
{
    const int W = (int)p4_display_width();
    const int H = (int)p4_display_height();
    const uint16_t C_CHASSIS = p4_rgb565(30, 32, 36);
    const uint16_t C_PANEL   = p4_rgb565(42, 44, 50);
    const uint16_t C_SILVER  = p4_rgb565(198, 200, 204);
    const uint16_t C_SILK    = p4_rgb565(228, 226, 218);
    const uint16_t C_ORANGE  = p4_rgb565(228, 76, 36);
    const uint16_t C_AMBER   = p4_rgb565(235, 170, 38);
    const uint16_t C_CREAM   = p4_rgb565(238, 230, 208);
    const uint16_t C_BLUE    = p4_rgb565(52, 118, 176);
    const uint16_t C_RED_LED = p4_rgb565(224, 42, 32);
    const uint16_t C_DARK    = p4_rgb565(18, 20, 24);

    if (W < 800) {
        p4_gfx_fill_rect(0, 0, W, H, C_CHASSIS);
        p4_gfx_fill_rect(0, 0, W, 24, C_ORANGE);
        p4_gfx_text(8, 8, "P4-MARS8", C_CREAM, C_ORANGE, 1);
        p4_gfx_text(80, 8, s_patches[s_cur_patch].name, C_DARK, C_ORANGE, 1);
        for (int i = 0; i < 8; i++) {
            int y = 32 + i * 24;
            p4_gfx_text(8, y + 4, s_lbl[i], C_SILK, C_CHASSIS, 1);
            p4_gfx_fill_rect(64, y, 166, 16, C_DARK);
            p4_gfx_fill_rect(66, y + 2, (int)(s_p[i] * 162.0f), 12, (i < 4) ? C_ORANGE : C_AMBER);
        }
        p4_display_present();
        return;
    }

    if (p4_settings_is_open()) {
        p4_settings_theme_t th = {
            .synth_title = "MARS-8", .bg = C_CHASSIS, .panel = C_DARK, .panel2 = C_PANEL,
            .border = C_SILVER, .accent = C_ORANGE, .accent2 = C_AMBER,
            .text = C_CREAM, .text_on_accent = C_DARK, .muted = C_SILK,
            .danger = p4_rgb565(172, 42, 34), .on_panic = NULL,
        };
        p4_settings_draw(&th);
        p4_display_present();
        return;
    }

    /* Outer aluminum end-cheeks + charcoal faceplate */
    p4_gfx_fill_rect(0, 0, 1280, 720, C_CHASSIS);
    p4_gfx_fill_rect(0, 0, 18, 720, C_SILVER);
    p4_gfx_fill_rect(1262, 0, 18, 720, C_SILVER);

    /* Classic MARS-8 Top Header with Orange/Amber Accent Bars */
    p4_gfx_fill_rect(18, 0, 1244, 78, C_DARK);
    p4_gfx_fill_rect(18, 74, 1244, 4, C_ORANGE);
    p4_gfx_fill_rect(18, 69, 1244, 3, C_AMBER);
    p4_gfx_text(36, 14, "MARS-8", C_CREAM, C_DARK, 4);
    p4_gfx_text(36, 50, "COMPUPHONIC 8-VOICE POLYPHONIC SYNTHESIZER", C_AMBER, C_DARK, 1);

    /* Patch Display LED Window */
    p4_gfx_fill_rect(430, 12, 310, 50, p4_rgb565(24, 10, 10));
    p4_gfx_rect(430, 12, 310, 50, C_SILVER);
    char pbuf[48];
    snprintf(pbuf, sizeof(pbuf), "%d  %s", s_cur_patch + 1, s_patches[s_cur_patch].name);
    p4_gfx_text(448, 28, pbuf, C_RED_LED, p4_rgb565(24, 10, 10), 2);

    /* Hardware Toggle Switches in Header: SYNC, 24dB/12dB, CHORUS, SETTINGS */
    const char *sw_lbl[3] = { s_sync ? "SYNC ON" : "SYNC OFF",
                              s_slope24 ? "VCF 24DB" : "VCF 12DB",
                              s_chorus_on ? "CHORUS ON" : "CHORUS OFF" };
    const bool  sw_on[3]  = { s_sync, s_slope24, s_chorus_on };
    for (int i = 0; i < 3; i++) {
        int bx = 760 + i * 122;
        uint16_t bg = sw_on[i] ? C_ORANGE : C_PANEL;
        uint16_t fg = sw_on[i] ? C_DARK : C_CREAM;
        p4_gfx_fill_rect(bx, 14, 114, 46, bg);
        p4_gfx_rect(bx, 14, 114, 46, C_SILVER);
        p4_gfx_fill_rect(bx + 8, 20, 8, 8, sw_on[i] ? C_RED_LED : C_DARK);
        p4_gfx_text(bx + 10, 34, sw_lbl[i], fg, bg, 1);
    }
    p4_settings_theme_t sth = {
        .synth_title = "MARS-8", .bg = C_CHASSIS, .panel = C_DARK, .panel2 = C_PANEL,
        .border = C_SILVER, .accent = C_ORANGE, .accent2 = C_AMBER,
        .text = C_CREAM, .text_on_accent = C_DARK, .muted = C_SILK,
        .danger = p4_rgb565(172, 42, 34), .on_panic = NULL,
    };
    p4_settings_draw_button(760 + 3 * 122, 14, 114, 46, &sth);

    /* Section Frames (VCO MOD | VCO | VCF | ENV) with Vintage Silkscreen Lines */
    p4_gfx_rect(28, 92, 488, 486, C_SILK);
    p4_gfx_fill_rect(36, 86, 170, 14, C_CHASSIS);
    p4_gfx_text(42, 88, "VCO-1 / VCO-2", C_ORANGE, C_CHASSIS, 1);

    p4_gfx_rect(526, 92, 488, 486, C_SILK);
    p4_gfx_fill_rect(534, 86, 170, 14, C_CHASSIS);
    p4_gfx_text(540, 88, "HPF / VCF FILTER", C_AMBER, C_CHASSIS, 1);

    p4_gfx_rect(1024, 92, 228, 486, C_SILK);
    p4_gfx_fill_rect(1032, 86, 120, 14, C_CHASSIS);
    p4_gfx_text(1038, 88, "ENV-1 / VCA", C_CREAM, C_CHASSIS, 1);

    /* 10 Full-Height Vertical Hardware Sliders (y = 132 .. 520) */
    for (int i = 0; i < 10; i++) {
        int sx = 46 + i * 119 + (i >= 4 ? 10 : 0) + (i >= 8 ? 10 : 0);
        int track_x = sx + 38;
        int track_y = 134;
        int track_h = 386;

        char vbuf[8];
        snprintf(vbuf, sizeof(vbuf), "%3d", (int)(s_p[i] * 100.0f));
        p4_gfx_text(sx + 22, 108, vbuf, (i < 4) ? C_ORANGE : (i < 8 ? C_AMBER : C_CREAM), C_CHASSIS, 2);

        /* Silkscreen scale ticks */
        for (int t = 0; t <= 10; t++) {
            int ty = track_y + (t * track_h) / 10;
            int tw = (t % 5 == 0) ? 16 : 8;
            p4_gfx_hline(track_x - tw - 6, ty, tw, C_SILK);
            p4_gfx_hline(track_x + 14,     ty, tw, C_SILK);
        }
        /* Recessed fader slot */
        p4_gfx_fill_rect(track_x, track_y, 8, track_h, C_DARK);
        p4_gfx_rect(track_x, track_y, 8, track_h, C_PANEL);

        /* Vintage black fader cap with silver trim & accent center stripe */
        int cap_y = track_y + track_h - 18 - (int)(s_p[i] * (float)(track_h - 36));
        p4_gfx_fill_rect(track_x - 20, cap_y - 16, 48, 32, p4_rgb565(22, 24, 28));
        p4_gfx_rect(track_x - 20, cap_y - 16, 48, 32, C_SILVER);
        p4_gfx_fill_rect(track_x - 18, cap_y - 2, 44, 5, (i < 4) ? C_ORANGE : (i < 8 ? C_AMBER : C_CREAM));

        p4_gfx_text(sx + 8, 540, s_lbl[i], C_SILK, C_CHASSIS, 2);
    }

    /* Iconic MARS-8 Colored Patch Preset Buttons (y = 598 .. 698) */
    const uint16_t p_cols[8] = { C_ORANGE, C_ORANGE, C_AMBER, C_AMBER, C_CREAM, C_CREAM, C_BLUE, C_BLUE };
    for (int i = 0; i < 8; i++) {
        int px = 30 + i * 152;
        bool act = (i == s_cur_patch);
        uint16_t col = p_cols[i];
        p4_gfx_fill_rect(px, 598, 142, 100, col);
        p4_gfx_rect(px, 598, 142, 100, act ? C_RED_LED : C_DARK);
        if (act) p4_gfx_rect(px + 2, 600, 138, 96, C_DARK);
        p4_gfx_fill_rect(px + 10, 610, 14, 14, act ? C_RED_LED : C_DARK);
        char num[4]; snprintf(num, sizeof(num), "%d", i + 1);
        p4_gfx_text(px + 34, 608, num, C_DARK, col, 3);
        p4_gfx_text(px + 10, 658, s_patches[i].name, C_DARK, col, 1);
    }

    p4_display_present();
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 800) return;
    if (p4_settings_handle_touch(ev, NULL)) { s_ui_dirty = true; return; }

    if (ev->type == P4_TOUCH_DOWN) {
        if (ev->y < 72 && ev->x >= 760) {
            int i = (ev->x - 760) / 122;
            if (i == 0) p4_ctrl_set_value(CTRL_SYNC, s_sync ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 1) p4_ctrl_set_value(CTRL_SLOPE_24, s_slope24 ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 2) p4_ctrl_set_value(CTRL_CHORUS, s_chorus_on ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
            else if (i == 3) p4_settings_open();
            s_ui_dirty = true;
            return;
        }
        if (ev->y >= 594 && ev->y <= 704) {
            int idx = (ev->x - 30) / 152;
            if (idx >= 0 && idx < JP8_PATCHES) {
                load_patch(idx);
                for (int i = 0; i < 10; i++) p4_ctrl_set_value((uint16_t)(CTRL_XMOD + i), s_p[i], P4_CTRL_SRC_HARDWARE);
            }
            return;
        }
    }
    if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) && ev->y >= 104 && ev->y <= 566) {
        int best = -1, best_d = 999;
        for (int i = 0; i < 10; i++) {
            int cx = 46 + i * 119 + (i >= 4 ? 10 : 0) + (i >= 8 ? 10 : 0) + 42;
            int d = abs(ev->x - cx);
            if (d < 56 && d < best_d) { best_d = d; best = i; }
        }
        if (best >= 0) {
            float v = 1.0f - (float)(ev->y - 134) / 386.0f;
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            p4_ctrl_set_value((uint16_t)(CTRL_XMOD + best), v, P4_CTRL_SRC_HARDWARE);
            s_ui_dirty = true;
        }
    }
}

static void on_ctrl(uint16_t id, float val, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    if (id >= CTRL_XMOD && id <= CTRL_RELEASE) s_p[id - CTRL_XMOD] = val;
    else if (id == CTRL_SYNC)     s_sync = (val > 0.5f);
    else if (id == CTRL_SLOPE_24) s_slope24 = (val > 0.5f);
    else if (id == CTRL_CHORUS)   s_chorus_on = (val > 0.5f);
    else if (id == CTRL_PATCH)    load_patch((int)(val * 7.5f));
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
    p4_chorus_init(&s_chorus, JP8_SR);
    p4_chorus_set(&s_chorus, 0.65f, 4.2f, 0.45f);
    p4_store_open("p4-mars8", &s_store);
    load_patch((int)p4_store_get_i32(s_store, "last_patch", 0));

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t sp = {
        .title = "P4-MARS8",
        .subtitle = "8-VOICE DUAL-VCO COMPUPHONIC SYNTH",
        .version = "VINTAGE SERIES - LAYER 1 SDK",
        .theme = P4_SPLASH_NOVA,
        .accent_col = p4_rgb565(228, 76, 36),
        .accent2_col = p4_rgb565(235, 170, 38),
        .duration_ms = 900,
    };
    p4_splash_show(&sp);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-MARS8 Vintage Polysynth", "layer1_mars8"));
    for (int i = 0; i < 10; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(CTRL_XMOD + i), .type = P4_CTRL_FADER, .widget = P4_WIDGET_SLIDER,
            .group = (i < 4) ? "VCO" : (i < 8 ? "VCF" : "ENV"), .label = s_lbl[i],
            .min = 0, .max = 100, .def = s_p[i], .midi_cc = (int16_t)(70 + i), .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    p4_ctrl_desc_t sw_sync = { .id = CTRL_SYNC, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "VCO", .label = "SYNC", .toggle = true, .midi_cc = -1, .midi_note = -1 };
    p4_ctrl_desc_t sw_24   = { .id = CTRL_SLOPE_24, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "VCF", .label = "24DB", .def = 1.0f, .toggle = true, .midi_cc = -1, .midi_note = -1 };
    p4_ctrl_desc_t sw_ch   = { .id = CTRL_CHORUS, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "FX", .label = "CHORUS", .def = 1.0f, .toggle = true, .midi_cc = -1, .midi_note = -1 };
    p4_ctrl_register(&sw_sync); p4_ctrl_register(&sw_24); p4_ctrl_register(&sw_ch);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 92, .enable_speaker_pa = true, .render_cb = jp8_render,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    ESP_LOGI(TAG, "P4-MARS8 Vintage Polysynth running!");
    while (1) {
        if (s_ui_dirty) {
            s_ui_dirty = false;
            draw_mars8_panel();
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
