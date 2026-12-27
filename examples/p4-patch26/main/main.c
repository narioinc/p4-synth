/*
 * P4-PATCH26 — 4-Voice Polyphonic Semi-Modular Patch-Cord Synthesizer
 *
 * Vintage Cream & Orange Studio Aesthetic (1280x720 7" DSI Touch LCD):
 *   - Warm ivory/cream faceplates, vintage orange module headers, walnut side cheeks,
 *     metallic 3.5 mm input/output jacks, and realistic sagging Bezier patch cords.
 *
 * DSP Engine (Core 1 @ 48 kHz via Layer 1 p4_modular):
 *   - 12-module semi-modular rack (4-voice polyphonic + Mono toggle):
 *     MIDI/CLK, VCO 1, VCO 2, NOISE/SH, LFO 1, LFO 2,
 *     MIX/RM, VCF (SVF LP/BP/HP), ENV 1, ENV 2, VCA, FX/OUT (Stereo Delay + Scope).
 *   - Internal normalled routing plays immediately with zero cables; plugging any
 *     cable into a normalled jack overrides it cleanly with click-free gain ramping.
 *   - Tap-to-Patch AND Drag-to-Patch touch workflow, per-cable Attenuverter
 *     (-100%..+100%), SOLID / GHOST / HIDE cable visibility, and 8 factory patches.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"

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
#include "p4synth/p4_fx.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_modular.h"

static const char *TAG = "p4_patch26";

#define P26_SR          48000.0f
#define P26_VOICES      4
#define P26_NUM_MODS    12
#define P26_NUM_PATCHES 8
#define P26_DELAY_LEN   48000 /* 1.0s stereo delay in PSRAM/BSS */

/* Module IDs */
enum {
    MOD_MIDI = 0,
    MOD_VCO1,
    MOD_VCO2,
    MOD_NOISE,
    MOD_LFO1,
    MOD_LFO2,
    MOD_MIX,
    MOD_VCF,
    MOD_ENV1,
    MOD_ENV2,
    MOD_VCA,
    MOD_FXOUT,
};

/* Parameter indices per module (up to 4 params each) */
typedef struct {
    float p[P26_NUM_MODS][4];
} p26_params_t;

/* Per-voice DSP state */
typedef struct {
    bool    active;
    bool    gate;
    uint8_t note;
    float   vel;
    float   pitch_cur;     /* 1V/Oct smoothed (0.0 = C4 / MIDI 60) */
    float   pitch_tgt;
    float   vco1_ph;
    float   vco2_ph;
    float   sub_ph;
    float   vco1_prev_ph;
    float   env1_val;
    int     env1_stage;    /* 0=idle,1=atk,2=dec,3=sus,4=rel */
    float   env2_val;
    int     env2_stage;
    bool    env1_prev_gate;
    bool    env2_prev_gate;
    p4_cytomic_svf_t svf;
} p26_voice_t;

/* Global DSP state (large buffers placed in 32 MB PSRAM to keep internal DMA SRAM free) */
static EXT_RAM_BSS_ATTR p4_mod_graph_t s_graph;
static p26_voice_t    s_voices[P26_VOICES];
static p26_params_t   s_prm;
static int            s_next_voice = 0;

static float          s_clk_ph = 0.0f;
static float          s_lfo1_ph = 0.0f;
static float          s_lfo2_ph = 0.0f;
static float          s_sh_ph = 0.0f;
static float          s_sh_held = 0.0f;
static float          s_sh_slew = 0.0f;
static bool           s_sh_prev_trig = false;
static uint32_t       s_rng = 0x2600BEEFu;
static float          s_pink_b0 = 0.0f, s_pink_b1 = 0.0f, s_pink_b2 = 0.0f;

static EXT_RAM_BSS_ATTR float s_dly_l[P26_DELAY_LEN];
static EXT_RAM_BSS_ATTR float s_dly_r[P26_DELAY_LEN];
static uint32_t       s_dly_wr = 0;
static float          s_dc_xl = 0.0f, s_dc_yl = 0.0f;
static float          s_dc_xr = 0.0f, s_dc_yr = 0.0f;

/* Stereo output from FX/OUT module captured for audio callback */
static float          s_master_l[P4_AUDIO_MAX_BLOCK_FRAMES];
static float          s_master_r[P4_AUDIO_MAX_BLOCK_FRAMES];
static float          s_scope_buf[128];

/* UI & Mode State */
static volatile bool  s_poly_mode   = true;   /* true=4-voice, false=mono */
static volatile int   s_cable_vis   = 0;      /* 0=SOLID, 1=GHOST, 2=HIDE */
static volatile int   s_cur_patch   = 0;
static volatile bool  s_sd_bank     = false;  /* false=Factory, true=SD User Bank */
static bool           s_sd_exists[P26_NUM_PATCHES];
static char           s_toast_msg[48] = {0};
static int            s_toast_ticks = 0;
static volatile int   s_sel_mod     = MOD_VCF;
static volatile int   s_sel_cable   = -1;
static volatile bool  s_audition_on = false;
static volatile bool  s_ui_dirty    = true;
static uint8_t        s_next_color  = 0;

/* Touch patching state */
static bool           s_patch_pending = false;
static uint8_t        s_patch_src_mod = 0;
static uint8_t        s_patch_src_port = 0;
static bool           s_drag_cable    = false;
static int            s_drag_x = 0, s_drag_y = 0;
static int            s_drag_slider_mod = -1;
static int            s_drag_slider_idx = -1;
static bool           s_drag_atten = false;

/* Vintage Cream & Orange Palette */
#define COL_WALNUT      p4_rgb565(64, 38, 22)
#define COL_CHASSIS     p4_rgb565(36, 30, 26)
#define COL_CREAM       p4_rgb565(244, 236, 218)
#define COL_CREAM_DARK  p4_rgb565(224, 212, 188)
#define COL_CREAM_LINE  p4_rgb565(184, 170, 144)
#define COL_ORANGE      p4_rgb565(228, 98, 26)
#define COL_ORANGE_HI   p4_rgb565(248, 142, 48)
#define COL_ORANGE_DK   p4_rgb565(168, 66, 16)
#define COL_INK         p4_rgb565(42, 34, 28)
#define COL_INK_MID     p4_rgb565(104, 92, 78)
#define COL_SLIDER_BG   p4_rgb565(198, 186, 162)
#define COL_JACK_IN     p4_rgb565(212, 212, 206)
#define COL_JACK_OUT    p4_rgb565(234, 168, 54)
#define COL_JACK_HOLE   p4_rgb565(24, 20, 18)
#define COL_SCOPE_BG    p4_rgb565(28, 34, 28)
#define COL_SCOPE_TR    p4_rgb565(250, 152, 44)
#define COL_WHITE       p4_rgb565(252, 248, 238)

#define RGB565_C(r,g,b) ((uint16_t)((((uint16_t)((r) & 0xF8)) << 8) | (((uint16_t)((g) & 0xFC)) << 3) | ((b) >> 3)))

static const uint16_t s_cord_cols[8] = {
    RGB565_C(218, 56, 38),   /* Vermilion Red */
    RGB565_C(232, 168, 28),  /* Mustard Gold */
    RGB565_C(36, 138, 152),  /* Studio Teal */
    RGB565_C(236, 108, 28),  /* Vintage Orange */
    RGB565_C(74, 142, 68),   /* Olive Green */
    RGB565_C(142, 68, 136),  /* Studio Plum */
    RGB565_C(56, 52, 48),    /* Charcoal */
    RGB565_C(62, 102, 178),  /* Cobalt Blue */
};

/* Module UI Metadata */
typedef struct {
    const char *title;
    uint8_t     num_params;
    const char *param_lbl[4];
    uint8_t     num_in;
    const char *in_lbl[4];
    uint8_t     num_out;
    const char *out_lbl[3];
    bool        is_modulator; /* Slightly different warm header accent */
} p26_mod_ui_t;

static const p26_mod_ui_t s_mod_ui[P26_NUM_MODS] = {
    [MOD_MIDI]  = { "01 MIDI/CLK", 3, { "TEMPO", "GLIDE", "OCT", "" },       0, { "", "", "", "" },             3, { "PIT", "GAT", "CLK" }, true  },
    [MOD_VCO1]  = { "02 VCO 1",    3, { "TUNE", "PW", "FM", "" },           3, { "PIT", "FM", "PWM", "" },     3, { "SAW", "PLS", "SUB" }, false },
    [MOD_VCO2]  = { "03 VCO 2",    3, { "DETUN", "SEMI", "FM", "" },        3, { "PIT", "FM", "SYN", "" },     3, { "SAW", "TRI", "SIN" }, false },
    [MOD_NOISE] = { "04 NOISE/SH", 3, { "RATE", "SLEW", "LVL", "" },        2, { "TRG", "IN", "", "" },        3, { "WHT", "PNK", "S+H" }, true  },
    [MOD_LFO1]  = { "05 LFO 1",    3, { "RATE", "SHAPE", "DPTH", "" },      1, { "RAT", "", "", "" },          3, { "OUT", "INV", "SQR" }, true  },
    [MOD_LFO2]  = { "06 LFO 2",    3, { "RATE", "SHAPE", "DPTH", "" },      1, { "RAT", "", "", "" },          3, { "OUT", "INV", "SQR" }, true  },
    [MOD_MIX]   = { "07 MIX / RM", 3, { "IN 1", "IN 2", "IN3/R", "" },      4, { "IN1", "IN2", "IN3", "RM" },  2, { "MIX", "RM", "" },     false },
    [MOD_VCF]   = { "08 VCF SVF",  3, { "CUT", "RESO", "CV", "" },          3, { "AUD", "CV1", "CV2", "" },    3, { "LP", "BP", "HP" },    false },
    [MOD_ENV1]  = { "09 ENV 1",    4, { "ATK", "DEC", "SUS", "REL" },       1, { "GAT", "", "", "" },          2, { "OUT", "INV", "" },    true  },
    [MOD_ENV2]  = { "10 ENV 2",    4, { "ATK", "DEC", "SUS", "REL" },       1, { "GAT", "", "", "" },          2, { "OUT", "INV", "" },    true  },
    [MOD_VCA]   = { "11 VCA",      3, { "LVL", "BIAS", "CV", "" },          2, { "AUD", "CV", "", "" },        1, { "OUT", "", "" },       false },
    [MOD_FXOUT] = { "12 FX / OUT", 4, { "TIME", "FDBK", "MIX", "VOL" },     2, { "IN", "DLY", "", "" },        0, { "", "", "" },          false },
};

/* ============================================================================
 * Fast DSP Helpers
 * ============================================================================ */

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

static inline float fast_noise(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return ((float)(int32_t)s_rng) * (1.0f / 2147483648.0f);
}

static inline float fast_tanh_soft(float x)
{
    if (x > 2.5f) return 1.0f;
    if (x < -2.5f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

static inline float pitch_to_freq(float oct_cv)
{
    if (oct_cv < -4.5f) oct_cv = -4.5f;
    if (oct_cv >  5.5f) oct_cv =  5.5f;
    return 261.6256f * p4_fast_exp2f(oct_cv);
}

static inline float eval_lfo_wave(float ph, float shape)
{
    /* shape: 0..0.33=Tri, 0.33..0.66=Sine, 0.66..1.0=Saw */
    if (shape < 0.33f) {
        return 1.0f - 4.0f * fabsf(ph - 0.5f);
    } else if (shape < 0.66f) {
        return sinf(ph * 6.2831853f);
    } else {
        return 2.0f * ph - 1.0f;
    }
}

static inline float run_adsr(float *val, int *stage, bool *prev_gate,
                             bool gate, float a, float d, float s, float r)
{
    if (gate && !(*prev_gate)) *stage = 1;
    if (!gate && (*prev_gate)) *stage = 4;
    *prev_gate = gate;

    float atk_r = 1.0f / (0.002f * P26_SR + a * a * 2.2f * P26_SR);
    float dec_r = 1.0f / (0.005f * P26_SR + d * d * 2.5f * P26_SR);
    float rel_r = 1.0f / (0.006f * P26_SR + r * r * 3.0f * P26_SR);

    switch (*stage) {
        case 1:
            *val += atk_r;
            if (*val >= 1.0f) { *val = 1.0f; *stage = 2; }
            break;
        case 2:
            *val -= dec_r;
            if (*val <= s) { *val = s; *stage = 3; }
            break;
        case 3:
            *val += (s - *val) * 0.002f;
            break;
        case 4:
            *val -= rel_r;
            if (*val <= 0.0f) { *val = 0.0f; *stage = 0; }
            break;
        default:
            *val = 0.0f;
            break;
    }
    return *val;
}

/* ============================================================================
 * 12 Modular DSP Node Callbacks (Core 1)
 * ============================================================================ */

static void mod_midi_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)in; (void)conn; (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    float bpm = 50.0f + s_prm.p[MOD_MIDI][0] * 190.0f;
    float glide = s_prm.p[MOD_MIDI][1];
    float oct_shift = floorf(s_prm.p[MOD_MIDI][2] * 4.0f + 0.5f) - 2.0f; /* -2..+2 oct */
    float glide_c = (glide < 0.02f) ? 1.0f : (1.0f / (1.0f + glide * glide * 0.35f * P26_SR));
    float clk_inc = (bpm / 60.0f) * 2.0f / P26_SR; /* 8th note clock */

    for (size_t k = 0; k < n; k++) {
        vc->pitch_cur += (vc->pitch_tgt - vc->pitch_cur) * glide_c;
        out[0][k] = vc->pitch_cur + oct_shift;
        out[1][k] = vc->gate ? 1.0f : 0.0f;
        if (v == 0) {
            s_clk_ph += clk_inc;
            if (s_clk_ph >= 1.0f) s_clk_ph -= 1.0f;
        }
        out[2][k] = (s_clk_ph < 0.25f) ? 1.0f : 0.0f;
    }
}

static void mod_vco1_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    const float *pit_in = conn[0] ? in[0] : s_graph.out_buf[MOD_MIDI][0][v];
    float tune_semi = (s_prm.p[MOD_VCO1][0] - 0.5f) * 24.0f; /* +-12 semi */
    float base_pw   = 0.10f + s_prm.p[MOD_VCO1][1] * 0.80f;
    float fm_amt    = s_prm.p[MOD_VCO1][2] * 2.5f;

    for (size_t k = 0; k < n; k++) {
        float oct = pit_in[k] + tune_semi * (1.0f / 12.0f);
        if (conn[1]) oct += in[1][k] * fm_amt;
        float dt = pitch_to_freq(oct) / P26_SR;
        if (dt > 0.45f) dt = 0.45f;
        if (dt < 0.0001f) dt = 0.0001f;

        float pw = base_pw + (conn[2] ? in[2][k] * 0.40f : 0.0f);
        if (pw < 0.06f) pw = 0.06f;
        if (pw > 0.94f) pw = 0.94f;

        vc->vco1_prev_ph = vc->vco1_ph;
        vc->vco1_ph += dt;
        if (vc->vco1_ph >= 1.0f) vc->vco1_ph -= 1.0f;

        vc->sub_ph += dt * 0.5f;
        if (vc->sub_ph >= 1.0f) vc->sub_ph -= 1.0f;

        float t = vc->vco1_ph;
        float saw = (2.0f * t - 1.0f) - polyblep(t, dt);
        float pls = ((t < pw) ? 1.0f : -1.0f) + polyblep(t, dt) - polyblep(fmodf(t - pw + 1.0f, 1.0f), dt);
        float sub = (vc->sub_ph < 0.5f) ? 0.85f : -0.85f;

        out[0][k] = saw * 0.65f;
        out[1][k] = pls * 0.65f;
        out[2][k] = sub * 0.65f;
    }
}

static void mod_vco2_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    const float *pit_in = conn[0] ? in[0] : s_graph.out_buf[MOD_MIDI][0][v];
    float detune_ct = (s_prm.p[MOD_VCO2][0] - 0.5f) * 1.0f; /* +-50 cents */
    float semi      = floorf((s_prm.p[MOD_VCO2][1] - 0.5f) * 24.0f + 0.5f); /* -12..+12 semi */
    float fm_amt    = s_prm.p[MOD_VCO2][2] * 2.5f;
    float prev_sync = 0.0f;

    for (size_t k = 0; k < n; k++) {
        float oct = pit_in[k] + (semi + detune_ct) * (1.0f / 12.0f);
        if (conn[1]) oct += in[1][k] * fm_amt;
        float dt = pitch_to_freq(oct) / P26_SR;
        if (dt > 0.45f) dt = 0.45f;
        if (dt < 0.0001f) dt = 0.0001f;

        if (conn[2]) {
            float s = in[2][k];
            if (prev_sync <= 0.0f && s > 0.0f) vc->vco2_ph = 0.0f;
            prev_sync = s;
        }

        vc->vco2_ph += dt;
        if (vc->vco2_ph >= 1.0f) vc->vco2_ph -= 1.0f;
        float t = vc->vco2_ph;

        float saw = (2.0f * t - 1.0f) - polyblep(t, dt);
        float tri = 1.0f - 4.0f * fabsf(t - 0.5f);
        float sinv = sinf(t * 6.2831853f);

        out[0][k] = saw * 0.65f;
        out[1][k] = tri * 0.68f;
        out[2][k] = sinv * 0.68f;
    }
}

static void mod_noise_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                         float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)v; (void)ctx;
    float sh_hz = 0.5f + s_prm.p[MOD_NOISE][0] * s_prm.p[MOD_NOISE][0] * 24.0f;
    float slew  = 1.0f - s_prm.p[MOD_NOISE][1] * 0.996f;
    float lvl   = 0.2f + s_prm.p[MOD_NOISE][2] * 0.8f;
    float inc   = sh_hz / P26_SR;

    for (size_t k = 0; k < n; k++) {
        float w = fast_noise();
        s_pink_b0 = 0.997f * s_pink_b0 + w * 0.029f;
        s_pink_b1 = 0.985f * s_pink_b1 + w * 0.032f;
        s_pink_b2 = 0.950f * s_pink_b2 + w * 0.048f;
        float pk = (s_pink_b0 + s_pink_b1 + s_pink_b2 + w * 0.18f) * 1.4f;

        bool trig = false;
        if (conn[0]) {
            bool hi = (in[0][k] > 0.4f);
            if (hi && !s_sh_prev_trig) trig = true;
            s_sh_prev_trig = hi;
        } else {
            s_sh_ph += inc;
            if (s_sh_ph >= 1.0f) { s_sh_ph -= 1.0f; trig = true; }
        }
        if (trig) {
            s_sh_held = conn[1] ? in[1][k] : w;
        }
        s_sh_slew += (s_sh_held - s_sh_slew) * slew;

        out[0][k] = w * lvl * 0.6f;
        out[1][k] = pk * lvl * 0.6f;
        out[2][k] = s_sh_slew * lvl;
    }
}

static void mod_lfo1_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)v; (void)ctx;
    float base_hz = 0.12f * powf(180.0f, s_prm.p[MOD_LFO1][0]);
    float shape   = s_prm.p[MOD_LFO1][1];
    float depth   = s_prm.p[MOD_LFO1][2];

    for (size_t k = 0; k < n; k++) {
        float hz = base_hz * (conn[0] ? powf(2.0f, in[0][k] * 2.0f) : 1.0f);
        s_lfo1_ph += hz / P26_SR;
        if (s_lfo1_ph >= 1.0f) s_lfo1_ph -= 1.0f;
        float w = eval_lfo_wave(s_lfo1_ph, shape) * depth;
        out[0][k] = w;
        out[1][k] = -w;
        out[2][k] = (s_lfo1_ph < 0.5f) ? depth : -depth;
    }
}

static void mod_lfo2_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)v; (void)ctx;
    float base_hz = 0.08f * powf(220.0f, s_prm.p[MOD_LFO2][0]);
    float shape   = s_prm.p[MOD_LFO2][1];
    float depth   = s_prm.p[MOD_LFO2][2];

    for (size_t k = 0; k < n; k++) {
        float hz = base_hz * (conn[0] ? powf(2.0f, in[0][k] * 2.0f) : 1.0f);
        s_lfo2_ph += hz / P26_SR;
        if (s_lfo2_ph >= 1.0f) s_lfo2_ph -= 1.0f;
        float w = eval_lfo_wave(s_lfo2_ph, shape) * depth;
        out[0][k] = w;
        out[1][k] = -w;
        out[2][k] = (s_lfo2_ph < 0.5f) ? depth : -depth;
    }
}

static void mod_mix_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                       float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    const float *i1 = conn[0] ? in[0] : s_graph.out_buf[MOD_VCO1][0][v];
    const float *i2 = conn[1] ? in[1] : s_graph.out_buf[MOD_VCO2][0][v];
    const float *i3 = conn[2] ? in[2] : s_graph.out_buf[MOD_NOISE][0][0];
    const float *rm = conn[3] ? in[3] : i2;

    float g1 = s_prm.p[MOD_MIX][0];
    float g2 = s_prm.p[MOD_MIX][1];
    float g3 = s_prm.p[MOD_MIX][2];

    for (size_t k = 0; k < n; k++) {
        float ring = i1[k] * rm[k] * 1.8f;
        out[0][k] = (i1[k] * g1 + i2[k] * g2 + (conn[2] ? i3[k] : ring) * g3) * 0.72f;
        out[1][k] = ring;
    }
}

static void mod_vcf_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                       float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    const float *aud = conn[0] ? in[0] : s_graph.out_buf[MOD_MIX][0][v];
    const float *cv1 = conn[1] ? in[1] : s_graph.out_buf[MOD_ENV2][0][v];

    float base_cut = s_prm.p[MOD_VCF][0];
    float reso     = 0.55f + s_prm.p[MOD_VCF][1] * 8.5f;
    float cv_amt   = s_prm.p[MOD_VCF][2];

    for (size_t k = 0; k < n; k++) {
        float c = base_cut + cv1[k] * cv_amt * 0.85f + (conn[2] ? in[2][k] * 0.65f : 0.0f);
        if (c < 0.01f) c = 0.01f;
        if (c > 0.99f) c = 0.99f;
        float hz = 38.0f * powf(360.0f, c);
        if ((k & 3) == 0) {
            p4_svf_set(&vc->svf, hz, reso);
        }
        float x = fast_tanh_soft(aud[k] * 1.15f);
        float v3 = x - vc->svf.ic2eq;
        float v1 = vc->svf.a1 * vc->svf.ic1eq + vc->svf.a2 * v3;
        float v2 = vc->svf.ic2eq + vc->svf.a2 * vc->svf.ic1eq + vc->svf.a3 * v3;
        vc->svf.ic1eq = 2.0f * v1 - vc->svf.ic1eq;
        vc->svf.ic2eq = 2.0f * v2 - vc->svf.ic2eq;
        out[0][k] = v2;
        out[1][k] = v1;
        out[2][k] = x - vc->svf.k * v1 - v2;
    }
}

static void mod_env1_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    const float *gt = conn[0] ? in[0] : s_graph.out_buf[MOD_MIDI][1][v];
    float a = s_prm.p[MOD_ENV1][0], d = s_prm.p[MOD_ENV1][1];
    float s = s_prm.p[MOD_ENV1][2], r = s_prm.p[MOD_ENV1][3];

    for (size_t k = 0; k < n; k++) {
        float e = run_adsr(&vc->env1_val, &vc->env1_stage, &vc->env1_prev_gate,
                           gt[k] > 0.4f, a, d, s, r);
        out[0][k] = e;
        out[1][k] = 1.0f - e;
    }
}

static void mod_env2_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                        float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    p26_voice_t *vc = &s_voices[v];
    const float *gt = conn[0] ? in[0] : s_graph.out_buf[MOD_MIDI][1][v];
    float a = s_prm.p[MOD_ENV2][0], d = s_prm.p[MOD_ENV2][1];
    float s = s_prm.p[MOD_ENV2][2], r = s_prm.p[MOD_ENV2][3];

    for (size_t k = 0; k < n; k++) {
        float e = run_adsr(&vc->env2_val, &vc->env2_stage, &vc->env2_prev_gate,
                           gt[k] > 0.4f, a, d, s, r);
        out[0][k] = e;
        out[1][k] = 1.0f - e;
    }
}

static void mod_vca_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                       float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)ctx;
    const float *aud = conn[0] ? in[0] : s_graph.out_buf[MOD_VCF][0][v];
    const float *cv  = conn[1] ? in[1] : s_graph.out_buf[MOD_ENV1][0][v];
    float lvl  = s_prm.p[MOD_VCA][0];
    float bias = s_prm.p[MOD_VCA][1];
    float cv_g = s_prm.p[MOD_VCA][2];

    for (size_t k = 0; k < n; k++) {
        float g = bias + cv[k] * cv_g;
        if (g < 0.0f) g = 0.0f;
        if (g > 1.3f) g = 1.3f;
        out[0][k] = aud[k] * g * lvl;
    }
}

static void mod_fxout_fn(int v, const float * const in[P4_MOD_MAX_IN], const bool conn[P4_MOD_MAX_IN],
                         float * const out[P4_MOD_MAX_OUT], size_t n, void *ctx)
{
    (void)v; (void)out; (void)ctx;
    float dly_tm = 0.04f + s_prm.p[MOD_FXOUT][0] * 0.72f;
    float dly_fb = s_prm.p[MOD_FXOUT][1] * 0.78f;
    float dly_mx = s_prm.p[MOD_FXOUT][2] * 0.70f;
    float vol    = s_prm.p[MOD_FXOUT][3] * 0.92f;
    const int nv = s_poly_mode ? P26_VOICES : 1;

    for (size_t k = 0; k < n; k++) {
        float dry = 0.0f;
        if (conn[0]) {
            dry = in[0][k];
        } else {
            for (int i = 0; i < nv; i++) {
                if (s_graph.voice_active[i]) dry += s_graph.out_buf[MOD_VCA][0][i][k];
            }
        }
        dry *= 0.55f;

        float tm = dly_tm + (conn[1] ? in[1][k] * 0.12f : 0.0f);
        if (tm < 0.015f) tm = 0.015f;
        if (tm > 0.92f)  tm = 0.92f;
        uint32_t d_l = (uint32_t)(tm * P26_SR);
        uint32_t d_r = (uint32_t)(tm * 0.74f * P26_SR);
        uint32_t rd_l = (s_dly_wr + P26_DELAY_LEN - d_l) % P26_DELAY_LEN;
        uint32_t rd_r = (s_dly_wr + P26_DELAY_LEN - d_r) % P26_DELAY_LEN;

        float wl = s_dly_l[rd_l];
        float wr = s_dly_r[rd_r];
        s_dly_l[s_dly_wr] = fast_tanh_soft(dry + wr * dly_fb);
        s_dly_r[s_dly_wr] = fast_tanh_soft(dry + wl * dly_fb);
        s_dly_wr = (s_dly_wr + 1) % P26_DELAY_LEN;

        float ol = dry * (1.0f - dly_mx * 0.4f) + wl * dly_mx;
        float or_ = dry * (1.0f - dly_mx * 0.4f) + wr * dly_mx;

        /* DC blocker + soft limiter for safe self-patching */
        float yl = ol - s_dc_xl + 0.995f * s_dc_yl; s_dc_xl = ol; s_dc_yl = yl;
        float yr = or_ - s_dc_xr + 0.995f * s_dc_yr; s_dc_xr = or_; s_dc_yr = yr;

        s_master_l[k] = fast_tanh_soft(yl * vol);
        s_master_r[k] = fast_tanh_soft(yr * vol);
        if (k < 128) s_scope_buf[k] = s_master_l[k];
    }
}

/* ============================================================================
 * Voice Allocation & Core 1 Audio Callback
 * ============================================================================ */

static void trigger_note_on(uint8_t note, float vel)
{
    int nv = s_poly_mode ? P26_VOICES : 1;
    int idx = 0;
    if (nv == 1) {
        idx = 0;
    } else {
        idx = -1;
        for (int i = 0; i < nv; i++) {
            if (!s_voices[i].active) { idx = i; break; }
        }
        if (idx < 0) {
            idx = s_next_voice % nv;
            s_next_voice = (s_next_voice + 1) % nv;
        }
    }
    p26_voice_t *vc = &s_voices[idx];
    vc->active = true;
    vc->gate = true;
    vc->note = note;
    vc->vel = vel;
    vc->pitch_tgt = ((float)note - 60.0f) * (1.0f / 12.0f);
    if (s_prm.p[MOD_MIDI][1] < 0.02f || nv > 1) vc->pitch_cur = vc->pitch_tgt;
}

static void trigger_note_off(uint8_t note)
{
    int nv = s_poly_mode ? P26_VOICES : 1;
    for (int i = 0; i < nv; i++) {
        if (s_voices[i].gate && s_voices[i].note == note) {
            s_voices[i].gate = false;
        }
    }
}

static void p26_render(float *left, float *right, size_t num_frames,
                       const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        if (events[i].type == P4_EVT_NOTE_ON && events[i].value > 0.0f) {
            trigger_note_on((uint8_t)events[i].id, events[i].value);
        } else if (events[i].type == P4_EVT_NOTE_OFF ||
                  (events[i].type == P4_EVT_NOTE_ON && events[i].value == 0.0f)) {
            trigger_note_off((uint8_t)events[i].id);
        }
    }

    int nv = s_poly_mode ? P26_VOICES : 1;
    p4_modular_set_num_voices(&s_graph, (uint8_t)nv);
    bool drone = (s_prm.p[MOD_VCA][1] > 0.04f);

    for (int v = 0; v < P26_VOICES; v++) {
        if (v >= nv) {
            p4_modular_set_voice_active(&s_graph, v, false);
            continue;
        }
        if (v == 0 && drone) {
            s_voices[0].active = true;
        } else if (!s_voices[v].gate && s_voices[v].env1_stage == 0 && s_voices[v].env1_val <= 0.0005f) {
            s_voices[v].active = false;
        }
        p4_modular_set_voice_active(&s_graph, v, s_voices[v].active);
    }

    p4_modular_process(&s_graph, num_frames);
    memcpy(left,  s_master_l, num_frames * sizeof(float));
    memcpy(right, s_master_r, num_frames * sizeof(float));
}

/* ============================================================================
 * 8 Classic Factory Patches (Params + Patch Cords)
 * ============================================================================ */

typedef struct {
    uint8_t sm, sp, dm, dp;
    float   gain;
    uint8_t col;
} p26_cable_def_t;

typedef struct {
    const char      *name;
    bool             poly;
    p26_params_t     prm;
    uint8_t          num_cables;
    p26_cable_def_t  cables[6];
} p26_patch_t;

static const p26_patch_t s_patches[P26_NUM_PATCHES] = {
    {
        .name = "01 INIT POLY", .poly = true,
        .prm = {{
            [MOD_MIDI]  = { 0.40f, 0.00f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.45f, 0.00f, 0.0f },
            [MOD_VCO2]  = { 0.62f, 0.50f, 0.00f, 0.0f },
            [MOD_NOISE] = { 0.35f, 0.05f, 0.50f, 0.0f },
            [MOD_LFO1]  = { 0.35f, 0.40f, 0.55f, 0.0f },
            [MOD_LFO2]  = { 0.22f, 0.20f, 0.40f, 0.0f },
            [MOD_MIX]   = { 0.78f, 0.68f, 0.00f, 0.0f },
            [MOD_VCF]   = { 0.34f, 0.28f, 0.65f, 0.0f },
            [MOD_ENV1]  = { 0.04f, 0.32f, 0.70f, 0.34f },
            [MOD_ENV2]  = { 0.03f, 0.38f, 0.25f, 0.30f },
            [MOD_VCA]   = { 0.85f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.36f, 0.35f, 0.28f, 0.86f },
        }},
        .num_cables = 1,
        .cables = {
            { MOD_LFO1, 0, MOD_VCO1, 2, 0.55f, 3 }, /* LFO1 -> VCO1 PWM */
        },
    },
    {
        .name = "02 FM BELLS", .poly = true,
        .prm = {{
            [MOD_MIDI]  = { 0.40f, 0.00f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.50f, 0.72f, 0.0f },
            [MOD_VCO2]  = { 0.50f, 0.79f, 0.00f, 0.0f }, /* +7 semi ratio */
            [MOD_NOISE] = { 0.30f, 0.10f, 0.40f, 0.0f },
            [MOD_LFO1]  = { 0.42f, 0.50f, 0.22f, 0.0f },
            [MOD_LFO2]  = { 0.18f, 0.40f, 0.35f, 0.0f },
            [MOD_MIX]   = { 0.85f, 0.20f, 0.18f, 0.0f },
            [MOD_VCF]   = { 0.68f, 0.18f, 0.35f, 0.0f },
            [MOD_ENV1]  = { 0.01f, 0.58f, 0.08f, 0.62f },
            [MOD_ENV2]  = { 0.01f, 0.45f, 0.05f, 0.48f },
            [MOD_VCA]   = { 0.88f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.44f, 0.48f, 0.42f, 0.86f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_VCO2, 2, MOD_VCO1, 1, 0.78f, 0 }, /* VCO2.SIN -> VCO1.FM */
            { MOD_VCO1, 1, MOD_MIX,  0, 0.90f, 1 }, /* VCO1.PLS -> MIX.IN1 */
            { MOD_LFO1, 0, MOD_VCF,  2, 0.25f, 2 }, /* LFO1.OUT -> VCF.CV2 */
        },
    },
    {
        .name = "03 S+H ACID", .poly = false,
        .prm = {{
            [MOD_MIDI]  = { 0.55f, 0.12f, 0.25f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.30f, 0.00f, 0.0f },
            [MOD_VCO2]  = { 0.54f, 0.50f, 0.00f, 0.0f },
            [MOD_NOISE] = { 0.62f, 0.08f, 0.85f, 0.0f },
            [MOD_LFO1]  = { 0.52f, 0.80f, 0.70f, 0.0f },
            [MOD_LFO2]  = { 0.25f, 0.40f, 0.45f, 0.0f },
            [MOD_MIX]   = { 0.90f, 0.35f, 0.00f, 0.0f },
            [MOD_VCF]   = { 0.22f, 0.76f, 0.78f, 0.0f },
            [MOD_ENV1]  = { 0.01f, 0.22f, 0.15f, 0.18f },
            [MOD_ENV2]  = { 0.01f, 0.26f, 0.10f, 0.16f },
            [MOD_VCA]   = { 0.90f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.28f, 0.52f, 0.38f, 0.86f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_MIDI,  2, MOD_NOISE, 0, 1.00f, 1 }, /* CLK -> NOISE.TRG */
            { MOD_NOISE, 2, MOD_VCF,   2, 0.82f, 3 }, /* S+H -> VCF.CV2 */
            { MOD_VCO1,  2, MOD_MIX,   2, 0.55f, 4 }, /* VCO1.SUB -> MIX.IN3 */
        },
    },
    {
        .name = "04 KRELL GEN", .poly = false,
        .prm = {{
            [MOD_MIDI]  = { 0.38f, 0.18f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.40f, 0.45f, 0.0f },
            [MOD_VCO2]  = { 0.50f, 0.70f, 0.25f, 0.0f },
            [MOD_NOISE] = { 0.46f, 0.20f, 0.90f, 0.0f },
            [MOD_LFO1]  = { 0.44f, 0.15f, 0.85f, 0.0f },
            [MOD_LFO2]  = { 0.20f, 0.45f, 0.65f, 0.0f },
            [MOD_MIX]   = { 0.75f, 0.55f, 0.25f, 0.0f },
            [MOD_VCF]   = { 0.38f, 0.58f, 0.72f, 0.0f },
            [MOD_ENV1]  = { 0.08f, 0.36f, 0.10f, 0.34f },
            [MOD_ENV2]  = { 0.04f, 0.42f, 0.15f, 0.28f },
            [MOD_VCA]   = { 0.85f, 0.12f, 0.90f, 0.0f }, /* Slight bias keeps voice 0 alive */
            [MOD_FXOUT] = { 0.52f, 0.60f, 0.48f, 0.84f },
        }},
        .num_cables = 5,
        .cables = {
            { MOD_LFO1,  2, MOD_ENV1,  0, 1.00f, 0 }, /* LFO1.SQR -> ENV1.GAT */
            { MOD_LFO1,  2, MOD_NOISE, 0, 1.00f, 1 }, /* LFO1.SQR -> S+H.TRG */
            { MOD_NOISE, 2, MOD_VCO1,  0, 0.90f, 2 }, /* S+H -> VCO1.PIT */
            { MOD_NOISE, 2, MOD_LFO1,  0, 0.65f, 3 }, /* S+H -> LFO1.RAT */
            { MOD_LFO2,  0, MOD_VCF,   2, 0.55f, 5 }, /* LFO2 -> VCF.CV2 */
        },
    },
    {
        .name = "05 RING SCI", .poly = true,
        .prm = {{
            [MOD_MIDI]  = { 0.40f, 0.00f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.50f, 0.15f, 0.0f },
            [MOD_VCO2]  = { 0.74f, 0.72f, 0.00f, 0.0f },
            [MOD_NOISE] = { 0.35f, 0.10f, 0.50f, 0.0f },
            [MOD_LFO1]  = { 0.30f, 0.45f, 0.60f, 0.0f },
            [MOD_LFO2]  = { 0.58f, 0.20f, 0.50f, 0.0f },
            [MOD_MIX]   = { 0.25f, 0.25f, 0.92f, 0.0f },
            [MOD_VCF]   = { 0.52f, 0.45f, 0.55f, 0.0f },
            [MOD_ENV1]  = { 0.06f, 0.40f, 0.65f, 0.45f },
            [MOD_ENV2]  = { 0.12f, 0.45f, 0.30f, 0.40f },
            [MOD_VCA]   = { 0.85f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.48f, 0.55f, 0.45f, 0.86f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_MIX,  1, MOD_VCF,   0, 0.95f, 5 }, /* MIX.RM -> VCF.AUD */
            { MOD_LFO1, 0, MOD_VCO2,  1, 0.42f, 2 }, /* LFO1 -> VCO2.FM */
            { MOD_LFO2, 0, MOD_FXOUT, 1, 0.35f, 7 }, /* LFO2 -> DLY CV */
        },
    },
    {
        .name = "06 SYNC LEAD", .poly = false,
        .prm = {{
            [MOD_MIDI]  = { 0.45f, 0.24f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.45f, 0.00f, 0.0f },
            [MOD_VCO2]  = { 0.50f, 0.85f, 0.80f, 0.0f },
            [MOD_NOISE] = { 0.30f, 0.10f, 0.40f, 0.0f },
            [MOD_LFO1]  = { 0.48f, 0.45f, 0.28f, 0.0f },
            [MOD_LFO2]  = { 0.25f, 0.30f, 0.40f, 0.0f },
            [MOD_MIX]   = { 0.40f, 0.92f, 0.00f, 0.0f },
            [MOD_VCF]   = { 0.56f, 0.42f, 0.55f, 0.0f },
            [MOD_ENV1]  = { 0.01f, 0.28f, 0.80f, 0.22f },
            [MOD_ENV2]  = { 0.02f, 0.36f, 0.15f, 0.24f },
            [MOD_VCA]   = { 0.88f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.34f, 0.40f, 0.32f, 0.86f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_VCO1, 0, MOD_VCO2, 2, 1.00f, 0 }, /* VCO1.SAW -> VCO2.SYN */
            { MOD_ENV2, 0, MOD_VCO2, 1, 0.88f, 3 }, /* ENV2.OUT -> VCO2.FM */
            { MOD_LFO1, 0, MOD_VCO1, 1, 0.14f, 1 }, /* LFO1 -> VCO1.FM vibrato */
        },
    },
    {
        .name = "07 WARM PAD", .poly = true,
        .prm = {{
            [MOD_MIDI]  = { 0.35f, 0.00f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.50f, 0.00f, 0.0f },
            [MOD_VCO2]  = { 0.68f, 0.50f, 0.00f, 0.0f },
            [MOD_NOISE] = { 0.20f, 0.40f, 0.30f, 0.0f },
            [MOD_LFO1]  = { 0.22f, 0.45f, 0.72f, 0.0f },
            [MOD_LFO2]  = { 0.14f, 0.45f, 0.58f, 0.0f },
            [MOD_MIX]   = { 0.72f, 0.72f, 0.12f, 0.0f },
            [MOD_VCF]   = { 0.38f, 0.24f, 0.42f, 0.0f },
            [MOD_ENV1]  = { 0.46f, 0.40f, 0.82f, 0.66f },
            [MOD_ENV2]  = { 0.52f, 0.48f, 0.55f, 0.62f },
            [MOD_VCA]   = { 0.84f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.50f, 0.48f, 0.46f, 0.86f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_VCO1, 1, MOD_MIX, 0, 0.85f, 2 }, /* VCO1.PLS -> MIX.IN1 */
            { MOD_LFO1, 0, MOD_VCO1, 2, 0.75f, 1 }, /* LFO1 -> VCO1.PWM */
            { MOD_LFO2, 0, MOD_VCF,  2, 0.32f, 4 }, /* LFO2 -> VCF.CV2 */
        },
    },
    {
        .name = "08 FEEDBACK", .poly = true,
        .prm = {{
            [MOD_MIDI]  = { 0.42f, 0.08f, 0.50f, 0.0f },
            [MOD_VCO1]  = { 0.50f, 0.38f, 0.52f, 0.0f },
            [MOD_VCO2]  = { 0.58f, 0.50f, 0.20f, 0.0f },
            [MOD_NOISE] = { 0.40f, 0.15f, 0.60f, 0.0f },
            [MOD_LFO1]  = { 0.32f, 0.20f, 0.55f, 0.0f },
            [MOD_LFO2]  = { 0.24f, 0.50f, 0.45f, 0.0f },
            [MOD_MIX]   = { 0.76f, 0.62f, 0.24f, 0.0f },
            [MOD_VCF]   = { 0.44f, 0.62f, 0.62f, 0.0f },
            [MOD_ENV1]  = { 0.03f, 0.38f, 0.65f, 0.36f },
            [MOD_ENV2]  = { 0.02f, 0.35f, 0.30f, 0.32f },
            [MOD_VCA]   = { 0.82f, 0.00f, 1.00f, 0.0f },
            [MOD_FXOUT] = { 0.38f, 0.46f, 0.34f, 0.84f },
        }},
        .num_cables = 3,
        .cables = {
            { MOD_VCF, 1, MOD_VCO1, 1, 0.52f, 0 }, /* VCF.BP -> VCO1.FM (feedback!) */
            { MOD_VCF, 1, MOD_MIX,  2, 0.48f, 3 }, /* VCF.BP -> MIX.IN3 */
            { MOD_LFO1, 0, MOD_VCF, 2, 0.40f, 7 }, /* LFO1 -> VCF.CV2 */
        },
    },
};

#define P26_SD_MAGIC 0x50323631u /* "P261" */
#define P26_SD_DIR   "/sdcard/patches/patch26"

typedef struct {
    uint32_t        magic;
    uint8_t         poly;
    uint8_t         num_cables;
    uint8_t         rsv[2];
    p26_params_t    prm;
    p26_cable_def_t cables[P4_MOD_MAX_CABLES];
} p26_sd_patch_t;

static void set_toast(const char *msg)
{
    snprintf(s_toast_msg, sizeof(s_toast_msg), "%.47s", msg);
    s_toast_ticks = 60; /* ~2 seconds */
    s_ui_dirty = true;
}

static void scan_sd_patches(void)
{
    p4_sd_status_t st = {0};
    p4_sd_get_status(&st);
    for (int i = 0; i < P26_NUM_PATCHES; i++) {
        s_sd_exists[i] = false;
        if (!st.mounted) continue;
        char path[64];
        snprintf(path, sizeof(path), P26_SD_DIR "/slot_%d.p26", i + 1);
        struct stat fst;
        if (stat(path, &fst) == 0 && fst.st_size == (off_t)sizeof(p26_sd_patch_t)) {
            s_sd_exists[i] = true;
        }
    }
}

static bool save_sd_patch(int slot)
{
    if (slot < 0 || slot >= P26_NUM_PATCHES) return false;
    p4_sd_status_t st = {0};
    p4_sd_get_status(&st);
    if (!st.mounted) {
        set_toast("NO MICROSD CARD MOUNTED");
        return false;
    }
    mkdir("/sdcard/patches", 0755);
    mkdir(P26_SD_DIR, 0755);

    /* Allocate 64-byte aligned internal DMA buffer for clean SDMMC write */
    p26_sd_patch_t *blob = (p26_sd_patch_t *)heap_caps_aligned_alloc(
        64, ((sizeof(p26_sd_patch_t) + 63u) & ~63u), MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!blob) {
        set_toast("SAVE FAILED: LOW DMA RAM");
        return false;
    }
    memset(blob, 0, sizeof(*blob));
    blob->magic = P26_SD_MAGIC;
    blob->poly = s_poly_mode ? 1 : 0;
    memcpy(&blob->prm, &s_prm, sizeof(s_prm));

    const p4_mod_plan_t *plan = p4_modular_get_active_plan(&s_graph);
    uint8_t cnt = 0;
    for (int c = 0; c < P4_MOD_MAX_CABLES && cnt < P4_MOD_MAX_CABLES; c++) {
        if (!plan->cables[c].used) continue;
        blob->cables[cnt++] = (p26_cable_def_t){
            .sm = plan->cables[c].src_mod,
            .sp = plan->cables[c].src_port,
            .dm = plan->cables[c].dst_mod,
            .dp = plan->cables[c].dst_port,
            .gain = plan->cables[c].gain,
            .col = plan->cables[c].color_idx,
        };
    }
    blob->num_cables = cnt;

    char path[64];
    snprintf(path, sizeof(path), P26_SD_DIR "/slot_%d.p26", slot + 1);
    FILE *f = fopen(path, "wb");
    bool ok = false;
    if (f) {
        setvbuf(f, NULL, _IONBF, 0);
        ok = (fwrite(blob, 1, sizeof(p26_sd_patch_t), f) == sizeof(p26_sd_patch_t));
        fclose(f);
    }
    heap_caps_free(blob);

    if (ok) {
        s_sd_exists[slot] = true;
        s_sd_bank = true;
        char msg[48];
        snprintf(msg, sizeof(msg), "SAVED TO SD SLOT %02d (%u CORDS)", slot + 1, cnt);
        set_toast(msg);
    } else {
        set_toast("SD WRITE ERROR");
    }
    return ok;
}

static bool load_sd_patch(int slot)
{
    if (slot < 0 || slot >= P26_NUM_PATCHES) return false;
    char path[64];
    snprintf(path, sizeof(path), P26_SD_DIR "/slot_%d.p26", slot + 1);
    FILE *f = fopen(path, "rb");
    if (!f) {
        char msg[48];
        snprintf(msg, sizeof(msg), "SD SLOT %02d EMPTY - TAP SAVE SD", slot + 1);
        set_toast(msg);
        return false;
    }
    p26_sd_patch_t blob;
    size_t rd = fread(&blob, 1, sizeof(blob), f);
    fclose(f);
    if (rd != sizeof(blob) || blob.magic != P26_SD_MAGIC) {
        set_toast("INVALID SD PATCH FILE");
        return false;
    }
    s_cur_patch = slot;
    s_poly_mode = (blob.poly != 0);
    memcpy(&s_prm, &blob.prm, sizeof(s_prm));
    p4_modular_clear_cables(&s_graph);
    uint8_t cnt = blob.num_cables > P4_MOD_MAX_CABLES ? P4_MOD_MAX_CABLES : blob.num_cables;
    for (uint8_t i = 0; i < cnt; i++) {
        const p26_cable_def_t *c = &blob.cables[i];
        p4_modular_connect(&s_graph, c->sm, c->sp, c->dm, c->dp, c->gain, c->col);
    }
    p4_modular_commit(&s_graph);
    s_sel_cable = -1;
    s_patch_pending = false;
    char msg[48];
    snprintf(msg, sizeof(msg), "LOADED SD SLOT %02d (%u CORDS)", slot + 1, cnt);
    set_toast(msg);
    return true;
}

static void load_patch(int idx)
{
    if (idx < 0 || idx >= P26_NUM_PATCHES) return;
    s_cur_patch = idx;
    s_poly_mode = s_patches[idx].poly;
    memcpy(&s_prm, &s_patches[idx].prm, sizeof(s_prm));
    p4_modular_clear_cables(&s_graph);
    for (int i = 0; i < s_patches[idx].num_cables; i++) {
        const p26_cable_def_t *c = &s_patches[idx].cables[i];
        p4_modular_connect(&s_graph, c->sm, c->sp, c->dm, c->dp, c->gain, c->col);
    }
    p4_modular_commit(&s_graph);
    s_sel_cable = -1;
    s_patch_pending = false;
    s_ui_dirty = true;
}

/* ============================================================================
 * Geometry & Vintage Cream/Orange 2D Rendering (1280x720)
 * ============================================================================ */

static void mod_rect(int m, int *x, int *y, int *w, int *h)
{
    int col = m % 6;
    int row = m / 6;
    *w = 204;
    *h = 286;
    *x = 18 + col * 208;
    *y = 58 + row * 292;
}

static void jack_pos(int m, bool is_out, int port, int *jx, int *jy)
{
    int mx, my, mw, mh;
    mod_rect(m, &mx, &my, &mw, &mh);
    int cnt = is_out ? s_mod_ui[m].num_out : s_mod_ui[m].num_in;
    if (cnt < 1) cnt = 1;
    int step = mw / cnt;
    *jx = mx + step * port + step / 2;
    *jy = is_out ? (my + 256) : (my + 206);
}

static void draw_circle_filled(int cx, int cy, int r, uint16_t col)
{
    for (int dy = -r; dy <= r; dy++) {
        int dx = (int)sqrtf((float)(r * r - dy * dy));
        p4_gfx_hline(cx - dx, cy + dy, dx * 2 + 1, col);
    }
}

static void draw_thick_line(int x0, int y0, int x1, int y1, int thick, uint16_t col, bool ghost)
{
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int step = 0;
    int r = thick / 2;
    while (1) {
        if (!ghost || ((step & 3) < 2)) {
            for (int oy = -r; oy <= r; oy++) {
                for (int ox = -r; ox <= r; ox++) {
                    if (ox * ox + oy * oy <= r * r + 1) {
                        p4_gfx_pixel(x0 + ox, y0 + oy, col);
                    }
                }
            }
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
        step++;
    }
}

static p4_settings_theme_t p26_settings_theme(void)
{
    return (p4_settings_theme_t){
        .synth_title    = "PATCH-26",
        .bg             = COL_CREAM,
        .panel          = COL_CREAM_DARK,
        .panel2         = COL_SLIDER_BG,
        .border         = COL_CREAM_LINE,
        .accent         = COL_ORANGE,
        .accent2        = p4_rgb565(36, 138, 152),
        .text           = COL_INK,
        .text_on_accent = COL_WHITE,
        .muted          = COL_INK_MID,
        .danger         = p4_rgb565(192, 42, 32),
        .on_panic       = NULL,
    };
}

static void draw_hanging_cable(int x0, int y0, int x1, int y1, uint16_t col, bool selected, bool ghost)
{
    float dist = sqrtf((float)((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)));
    float droop = 42.0f + dist * 0.18f;
    if (droop > 125.0f) droop = 125.0f;
    int cx = (x0 + x1) / 2;
    int cy = (y0 > y1 ? y0 : y1) + (int)droop;
    if (cy > 642) cy = 642;

    uint8_t alpha = ghost ? 96 : 255;
    if (!ghost) {
        p4_gfx_bezier_quad(x0 + 2, y0 + 3, cx + 2, cy + 3, x1 + 2, y1 + 3, 3, COL_INK, 140);
    }
    p4_gfx_bezier_quad(x0, y0, cx, cy, x1, y1, selected ? 5 : 4, selected ? COL_WHITE : col, alpha);
    if (selected && !ghost) {
        p4_gfx_bezier_quad(x0, y0, cx, cy, x1, y1, 3, col, 255);
    }

    /* Metallic 3.5mm plug caps */
    p4_gfx_fill_circle(x0, y0, 8, COL_INK);
    p4_gfx_fill_circle(x0, y0, 6, col);
    p4_gfx_fill_circle(x0, y0, 2, COL_WHITE);
    p4_gfx_fill_circle(x1, y1, 8, COL_INK);
    p4_gfx_fill_circle(x1, y1, 6, col);
    p4_gfx_fill_circle(x1, y1, 2, COL_WHITE);
}

static void draw_module(int m, const p4_mod_plan_t *plan)
{
    int x, y, w, h;
    mod_rect(m, &x, &y, &w, &h);
    const p26_mod_ui_t *ui = &s_mod_ui[m];
    bool sel = (m == s_sel_mod);

    /* Cream faceplate & border */
    p4_gfx_fill_rect(x, y, w, h, COL_CREAM);
    p4_gfx_rect(x, y, w, h, sel ? COL_ORANGE : COL_CREAM_LINE);
    if (sel) p4_gfx_rect(x + 1, y + 1, w - 2, h - 2, COL_ORANGE);

    /* Vintage Orange / Burnt-Ochre header strip */
    uint16_t hdr_col = ui->is_modulator ? COL_ORANGE_DK : COL_ORANGE;
    p4_gfx_fill_rect(x + 2, y + 2, w - 4, 24, hdr_col);
    p4_gfx_text(x + 10, y + 8, ui->title, COL_WHITE, hdr_col, 2);
    /* Corner mounting screws */
    draw_circle_filled(x + w - 9, y + 14, 3, COL_CREAM_DARK);

    /* Parameters (horizontal vintage cream/orange sliders) */
    int sy = y + 32;
    int sh = (ui->num_params == 4) ? 28 : 34;
    for (int i = 0; i < ui->num_params; i++) {
        int ry = sy + i * sh;
        float val = s_prm.p[m][i];
        p4_gfx_text(x + 8, ry + 5, ui->param_lbl[i], COL_INK, COL_CREAM, 1);

        int bx = x + 62, bw = w - 72, bh = 16;
        p4_gfx_fill_rect(bx, ry + 2, bw, bh, COL_SLIDER_BG);
        p4_gfx_rect(bx, ry + 2, bw, bh, COL_CREAM_LINE);
        int fill = (int)(val * (float)(bw - 4));
        if (fill > 0) p4_gfx_fill_rect(bx + 2, ry + 4, fill, bh - 4, COL_ORANGE);
        /* Vintage charcoal slider thumb */
        int kx = bx + 2 + fill - 3;
        if (kx < bx + 1) kx = bx + 1;
        if (kx > bx + bw - 8) kx = bx + bw - 8;
        p4_gfx_fill_rect(kx, ry + 1, 7, bh + 2, COL_INK);
        p4_gfx_vline(kx + 3, ry + 3, bh - 2, COL_WHITE);
    }

    /* Live Oscilloscope in FX/OUT lower area instead of empty output row */
    if (m == MOD_FXOUT) {
        int sx = x + 8, sy2 = y + 228, sw = w - 16, sh2 = 50;
        p4_gfx_fill_rect(sx, sy2, sw, sh2, COL_SCOPE_BG);
        p4_gfx_rect(sx, sy2, sw, sh2, COL_INK);
        p4_gfx_hline(sx + 1, sy2 + sh2 / 2, sw - 2, p4_rgb565(46, 58, 46));
        int prev_y = sy2 + sh2 / 2;
        for (int i = 0; i < 64; i++) {
            int px = sx + 2 + (i * (sw - 4)) / 63;
            int py = sy2 + sh2 / 2 - (int)(s_scope_buf[i * 2] * (float)(sh2 / 2 - 4));
            if (py < sy2 + 2) py = sy2 + 2;
            if (py > sy2 + sh2 - 3) py = sy2 + sh2 - 3;
            if (i > 0) p4_gfx_line(sx + 2 + ((i - 1) * (sw - 4)) / 63, prev_y, px, py, COL_SCOPE_TR);
            prev_y = py;
        }
    }

    /* Patchbay Jack Recess */
    int py0 = y + 170;
    int ph = (m == MOD_FXOUT) ? 54 : 112;
    p4_gfx_fill_rect(x + 4, py0, w - 8, ph, COL_CREAM_DARK);
    p4_gfx_rect(x + 4, py0, w - 8, ph, COL_CREAM_LINE);

    /* Draw Input Jacks */
    for (int p = 0; p < ui->num_in; p++) {
        int jx, jy;
        jack_pos(m, false, p, &jx, &jy);
        p4_gfx_text(jx - 11, jy - 28, ui->in_lbl[p], COL_INK, COL_CREAM_DARK, 1);
        /* Check if patched to show colored halo even when cables hidden */
        uint16_t ring = COL_JACK_IN;
        for (int c = 0; c < P4_MOD_MAX_CABLES; c++) {
            if (plan->cables[c].used && plan->cables[c].dst_mod == m && plan->cables[c].dst_port == p) {
                ring = s_cord_cols[plan->cables[c].color_idx & 7];
                break;
            }
        }
        draw_circle_filled(jx, jy, 13, COL_INK_MID);
        draw_circle_filled(jx, jy, 11, ring);
        draw_circle_filled(jx, jy, 6, COL_JACK_HOLE);
    }

    /* Draw Output Jacks (Inverted orange badge — Eurorack convention) */
    for (int p = 0; p < ui->num_out; p++) {
        int jx, jy;
        jack_pos(m, true, p, &jx, &jy);
        bool is_src = (s_patch_pending && s_patch_src_mod == m && s_patch_src_port == p);
        p4_gfx_fill_rect(jx - 16, jy - 29, 32, 11, is_src ? COL_INK : COL_ORANGE);
        p4_gfx_text(jx - 11, jy - 27, ui->out_lbl[p], COL_WHITE, is_src ? COL_INK : COL_ORANGE, 1);

        uint16_t ring = is_src ? COL_WHITE : COL_JACK_OUT;
        draw_circle_filled(jx, jy, 13, COL_INK);
        draw_circle_filled(jx, jy, 11, ring);
        draw_circle_filled(jx, jy, 6, COL_JACK_HOLE);
    }
}

static void draw_patch26_ui(void)
{
    if (p4_settings_is_open()) {
        p4_settings_theme_t th = p26_settings_theme();
        p4_settings_draw(&th);
        p4_display_present();
        return;
    }
    const p4_mod_plan_t *plan = p4_modular_get_active_plan(&s_graph);
    p4_gfx_clear(COL_CHASSIS);

    /* Walnut side cheeks */
    p4_gfx_fill_rect(0, 0, 14, 720, COL_WALNUT);
    p4_gfx_fill_rect(1266, 0, 14, 720, COL_WALNUT);

    /* Top Header Bar */
    p4_gfx_fill_rect(14, 0, 1252, 52, COL_CHASSIS);
    p4_gfx_fill_rect(22, 8, 178, 36, COL_ORANGE);
    p4_gfx_text(34, 18, "PATCH-26", COL_WHITE, COL_ORANGE, 2);
    p4_gfx_text(212, 12, "4-VOICE SEMI-MODULAR", COL_CREAM, COL_CHASSIS, 2);
    p4_gfx_text(212, 34, "TAP OUT -> TAP IN OR DRAG CORDS", COL_ORANGE_HI, COL_CHASSIS, 1);

    /* Top Right Buttons (6 synth buttons + Gear SET button, x=582..1254) */
    const char *vis_lbl = (s_cable_vis == 0) ? "CORD:ON" : (s_cable_vis == 1 ? "CORD:DM" : "CORD:NO");
    const char *top_btns[6] = {
        s_poly_mode ? "POLY 4" : "MONO 1",
        vis_lbl,
        "CLEAR",
        s_audition_on ? "HLD:ON" : "HLD:NO",
        s_sd_bank ? "BNK:SD" : "BNK:FAC",
        "SAVE SD"
    };
    for (int i = 0; i < 6; i++) {
        int bx = 582 + i * 97;
        uint16_t bg = (i == 3 && s_audition_on) ? COL_ORANGE :
                      (i == 4 && s_sd_bank)     ? p4_rgb565(36, 138, 152) :
                      (i == 5)                  ? p4_rgb565(74, 142, 68) : COL_CREAM_DARK;
        uint16_t fg = ((i == 3 && s_audition_on) || (i == 4 && s_sd_bank) || i == 5)
                      ? COL_WHITE : COL_INK;
        p4_gfx_fill_rect(bx, 10, 91, 32, bg);
        p4_gfx_rect(bx, 10, 91, 32, COL_ORANGE_HI);
        p4_gfx_text(bx + 8, 20, top_btns[i], fg, bg, 1);
    }
    p4_settings_theme_t sth = p26_settings_theme();
    p4_settings_draw_button(582 + 6 * 97, 10, 91, 32, &sth);

    /* 12 Semi-Modular Panels */
    for (int m = 0; m < P26_NUM_MODS; m++) {
        draw_module(m, plan);
    }

    /* Hanging Patch Cords */
    if (s_cable_vis != 2) {
        bool ghost = (s_cable_vis == 1);
        for (int c = 0; c < P4_MOD_MAX_CABLES; c++) {
            const p4_mod_cable_t *cb = &plan->cables[c];
            if (!cb->used) continue;
            int x0, y0, x1, y1;
            jack_pos(cb->src_mod, true, cb->src_port, &x0, &y0);
            jack_pos(cb->dst_mod, false, cb->dst_port, &x1, &y1);
            draw_hanging_cable(x0, y0, x1, y1, s_cord_cols[cb->color_idx & 7], c == s_sel_cable, ghost);
        }
    }

    /* Live Dragging Cord */
    if (s_drag_cable) {
        int x0, y0;
        jack_pos(s_patch_src_mod, true, s_patch_src_port, &x0, &y0);
        draw_hanging_cable(x0, y0, s_drag_x, s_drag_y, COL_ORANGE_HI, true, false);
    }

    /* Bottom Toolbar: 8 Factory or SD User Patches + Cable Inspector / Attenuverter */
    p4_gfx_fill_rect(14, 646, 1252, 74, COL_CHASSIS);
    for (int i = 0; i < P26_NUM_PATCHES; i++) {
        int bx = 20 + i * 94;
        bool act = (i == s_cur_patch);
        uint16_t bg = act ? (s_sd_bank ? p4_rgb565(36, 138, 152) : COL_ORANGE) : COL_CREAM;
        uint16_t fg = act ? COL_WHITE : COL_INK;
        p4_gfx_fill_rect(bx, 654, 88, 56, bg);
        p4_gfx_rect(bx, 654, 88, 56, act ? COL_WHITE : COL_CREAM_LINE);
        if (s_sd_bank) {
            char line1[12];
            snprintf(line1, sizeof(line1), "SD SLOT %d", i + 1);
            p4_gfx_text(bx + 6, 666, line1, fg, bg, 1);
            const char *st = s_sd_exists[i] ? "SAVED" : "EMPTY";
            uint16_t stc = act ? COL_CREAM : (s_sd_exists[i] ? p4_rgb565(36, 138, 152) : COL_INK_MID);
            p4_gfx_text(bx + 6, 686, st, stc, bg, 1);
        } else {
            char line1[12];
            snprintf(line1, sizeof(line1), "%.11s", s_patches[i].name);
            p4_gfx_text(bx + 6, 666, line1, fg, bg, 1);
            p4_gfx_text(bx + 6, 686, s_patches[i].poly ? "POLY" : "MONO", act ? COL_CREAM : COL_ORANGE_DK, bg, 1);
        }
    }

    /* Right Cable Inspector Box (x=778..1260) */
    p4_gfx_fill_rect(778, 654, 482, 56, COL_CREAM_DARK);
    p4_gfx_rect(778, 654, 482, 56, COL_ORANGE);

    if (s_toast_ticks > 0) {
        p4_gfx_text(790, 676, s_toast_msg, p4_rgb565(36, 118, 48), COL_CREAM_DARK, 1);
    } else if (s_patch_pending) {
        char msg[48];
        snprintf(msg, sizeof(msg), "PATCH: %s.%s -> TAP INPUT JACK",
                 s_mod_ui[s_patch_src_mod].title + 3,
                 s_mod_ui[s_patch_src_mod].out_lbl[s_patch_src_port]);
        p4_gfx_text(790, 666, msg, COL_ORANGE_DK, COL_CREAM_DARK, 1);
        p4_gfx_fill_rect(1154, 664, 96, 36, COL_INK);
        p4_gfx_text(1174, 678, "CANCEL", COL_WHITE, COL_INK, 1);
    } else if (s_sel_cable >= 0 && s_sel_cable < P4_MOD_MAX_CABLES && plan->cables[s_sel_cable].used) {
        const p4_mod_cable_t *cb = &plan->cables[s_sel_cable];
        char msg[48];
        int pct = (int)(cb->gain * 100.0f);
        snprintf(msg, sizeof(msg), "%s.%s -> %s.%s  ATTN:%+d%%",
                 s_mod_ui[cb->src_mod].title + 3, s_mod_ui[cb->src_mod].out_lbl[cb->src_port],
                 s_mod_ui[cb->dst_mod].title + 3, s_mod_ui[cb->dst_mod].in_lbl[cb->dst_port], pct);
        p4_gfx_text(788, 660, msg, COL_INK, COL_CREAM_DARK, 1);

        /* Bipolar Attenuverter Slider (x=788..1138, y=682..702) */
        p4_gfx_fill_rect(788, 682, 350, 18, COL_SLIDER_BG);
        p4_gfx_rect(788, 682, 350, 18, COL_INK_MID);
        p4_gfx_vline(788 + 175, 682, 18, COL_INK);
        int cx = 788 + (int)((cb->gain + 1.0f) * 0.5f * 344.0f);
        p4_gfx_fill_rect(cx, 680, 8, 22, COL_ORANGE);

        /* Unplug button */
        p4_gfx_fill_rect(1152, 664, 98, 36, p4_rgb565(192, 42, 32));
        p4_gfx_text(1170, 678, "UNPLUG", COL_WHITE, p4_rgb565(192, 42, 32), 1);
    } else {
        int act_v = 0;
        for (int i = 0; i < P26_VOICES; i++) if (s_voices[i].active) act_v++;
        char msg[56];
        snprintf(msg, sizeof(msg), "CORDS:%d  VOICES:%d/%d  PATCH:%s",
                 plan->cable_count, act_v, s_poly_mode ? 4 : 1, s_patches[s_cur_patch].name);
        p4_gfx_text(790, 666, msg, COL_INK, COL_CREAM_DARK, 1);
        p4_gfx_text(790, 688, "TAP ANY PATCHED JACK TO EDIT OR UNPLUG", COL_INK_MID, COL_CREAM_DARK, 1);
    }

    p4_display_present();
}

/* ============================================================================
 * Touch Input Handling (Tap-to-Patch, Drag-to-Patch, Sliders & Buttons)
 * ============================================================================ */

static bool find_jack_at(int tx, int ty, int *out_mod, bool *out_is_out, int *out_port)
{
    for (int m = 0; m < P26_NUM_MODS; m++) {
        for (int p = 0; p < s_mod_ui[m].num_in; p++) {
            int jx, jy;
            jack_pos(m, false, p, &jx, &jy);
            if (abs(tx - jx) <= 22 && abs(ty - jy) <= 22) {
                *out_mod = m; *out_is_out = false; *out_port = p;
                return true;
            }
        }
        for (int p = 0; p < s_mod_ui[m].num_out; p++) {
            int jx, jy;
            jack_pos(m, true, p, &jx, &jy);
            if (abs(tx - jx) <= 22 && abs(ty - jy) <= 22) {
                *out_mod = m; *out_is_out = true; *out_port = p;
                return true;
            }
        }
    }
    return false;
}

static int find_cable_on_jack(int mod, bool is_out, int port)
{
    const p4_mod_plan_t *plan = p4_modular_get_active_plan(&s_graph);
    for (int c = P4_MOD_MAX_CABLES - 1; c >= 0; c--) {
        const p4_mod_cable_t *cb = &plan->cables[c];
        if (!cb->used) continue;
        if (is_out && cb->src_mod == mod && cb->src_port == port) return c;
        if (!is_out && cb->dst_mod == mod && cb->dst_port == port) return c;
    }
    return -1;
}

static void post_note(uint8_t note, float vel, bool on)
{
    p4_event_t ev = {
        .type = on ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
        .id = note,
        .value = on ? vel : 0.0f,
    };
    p4_audio_post_event(&ev);
}

static void toggle_audition(void)
{
    s_audition_on = !s_audition_on;
    if (s_audition_on) {
        post_note(60, 0.85f, true);
        if (s_poly_mode) {
            post_note(64, 0.78f, true);
            post_note(67, 0.75f, true);
        }
    } else {
        post_note(60, 0.0f, false);
        post_note(64, 0.0f, false);
        post_note(67, 0.0f, false);
    }
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    p4_settings_theme_t sth = p26_settings_theme();
    if (p4_settings_handle_touch(ev, &sth)) {
        s_ui_dirty = true;
        return;
    }
    int tx = ev->x, ty = ev->y;

    if (ev->type == P4_TOUCH_DOWN) {
        s_drag_slider_mod = -1;
        s_drag_atten = false;

        /* 1. Top Header Buttons (7 buttons, x=582..1261) */
        if (ty <= 52 && tx >= 582) {
            int i = (tx - 582) / 97;
            if (i == 0) s_poly_mode = !s_poly_mode;
            else if (i == 1) s_cable_vis = (s_cable_vis + 1) % 3;
            else if (i == 2) { p4_modular_clear_cables(&s_graph); p4_modular_commit(&s_graph); s_sel_cable = -1; }
            else if (i == 3) toggle_audition();
            else if (i == 4) { s_sd_bank = !s_sd_bank; if (s_sd_bank) scan_sd_patches(); }
            else if (i == 5) save_sd_patch(s_cur_patch);
            else if (i == 6) p4_settings_open();
            s_ui_dirty = true;
            return;
        }

        /* 2. Bottom Factory / SD Patches & Cable Inspector */
        if (ty >= 646) {
            if (tx >= 20 && tx < 772) {
                int idx = (tx - 20) / 94;
                if (idx >= 0 && idx < P26_NUM_PATCHES) {
                    if (s_sd_bank) {
                        s_cur_patch = idx;
                        if (s_sd_exists[idx]) load_sd_patch(idx);
                        else {
                            char msg[48];
                            snprintf(msg, sizeof(msg), "SLOT %02d EMPTY - TAP SAVE SD", idx + 1);
                            set_toast(msg);
                        }
                    } else {
                        load_patch(idx);
                    }
                }
                return;
            }
            if (s_patch_pending && tx >= 1150) {
                s_patch_pending = false;
                s_ui_dirty = true;
                return;
            }
            if (s_sel_cable >= 0) {
                if (tx >= 1150) {
                    p4_modular_disconnect(&s_graph, s_sel_cable);
                    p4_modular_commit(&s_graph);
                    s_sel_cable = -1;
                    s_ui_dirty = true;
                    return;
                }
                if (tx >= 784 && tx <= 1142 && ty >= 674) {
                    s_drag_atten = true;
                    float g = ((float)(tx - 788) / 350.0f) * 2.0f - 1.0f;
                    p4_modular_set_cable_gain(&s_graph, s_sel_cable, g);
                    p4_modular_commit(&s_graph);
                    s_ui_dirty = true;
                    return;
                }
            }
            return;
        }

        /* 3. Patchbay Jacks (Tap-to-Patch & Drag-to-Patch) */
        int jm = 0, jp = 0;
        bool jis_out = false;
        if (find_jack_at(tx, ty, &jm, &jis_out, &jp)) {
            s_sel_mod = jm;
            if (jis_out) {
                /* Start patching from output jack (supports both tap and drag) */
                s_patch_pending = true;
                s_patch_src_mod = (uint8_t)jm;
                s_patch_src_port = (uint8_t)jp;
                s_drag_cable = true;
                s_drag_x = tx; s_drag_y = ty;
                int existing = find_cable_on_jack(jm, true, jp);
                if (existing >= 0) s_sel_cable = existing;
            } else {
                /* Input jack tapped */
                if (s_patch_pending) {
                    int cid = p4_modular_connect(&s_graph, s_patch_src_mod, s_patch_src_port,
                                             (uint8_t)jm, (uint8_t)jp, 0.85f, s_next_color++ & 7);
                    p4_modular_commit(&s_graph);
                    s_sel_cable = cid;
                    s_patch_pending = false;
                } else {
                    int existing = find_cable_on_jack(jm, false, jp);
                    s_sel_cable = existing;
                }
            }
            s_ui_dirty = true;
            return;
        }

        /* 4. Module Sliders */
        for (int m = 0; m < P26_NUM_MODS; m++) {
            int mx, my, mw, mh;
            mod_rect(m, &mx, &my, &mw, &mh);
            if (tx >= mx && tx < mx + mw && ty >= my && ty < my + mh) {
                s_sel_mod = m;
                int sy = my + 32;
                int sh = (s_mod_ui[m].num_params == 4) ? 28 : 34;
                if (ty >= sy && ty < sy + sh * s_mod_ui[m].num_params && tx >= mx + 52) {
                    int pi = (ty - sy) / sh;
                    if (pi >= 0 && pi < s_mod_ui[m].num_params) {
                        s_drag_slider_mod = m;
                        s_drag_slider_idx = pi;
                        float v = (float)(tx - (mx + 62)) / (float)(mw - 72);
                        if (v < 0.0f) v = 0.0f;
                        if (v > 1.0f) v = 1.0f;
                        s_prm.p[m][pi] = v;
                    }
                }
                s_ui_dirty = true;
                return;
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE) {
        if (s_drag_cable) {
            s_drag_x = tx; s_drag_y = ty;
            s_ui_dirty = true;
        } else if (s_drag_slider_mod >= 0) {
            int mx, my, mw, mh;
            mod_rect(s_drag_slider_mod, &mx, &my, &mw, &mh);
            float v = (float)(tx - (mx + 62)) / (float)(mw - 72);
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            s_prm.p[s_drag_slider_mod][s_drag_slider_idx] = v;
            s_ui_dirty = true;
        } else if (s_drag_atten && s_sel_cable >= 0) {
            float g = ((float)(tx - 788) / 350.0f) * 2.0f - 1.0f;
            p4_modular_set_cable_gain(&s_graph, s_sel_cable, g);
            p4_modular_commit(&s_graph);
            s_ui_dirty = true;
        }
    } else if (ev->type == P4_TOUCH_UP) {
        if (s_drag_cable) {
            s_drag_cable = false;
            int jm = 0, jp = 0;
            bool jis_out = false;
            if (find_jack_at(tx, ty, &jm, &jis_out, &jp) && !jis_out) {
                int cid = p4_modular_connect(&s_graph, s_patch_src_mod, s_patch_src_port,
                                         (uint8_t)jm, (uint8_t)jp, 0.85f, s_next_color++ & 7);
                p4_modular_commit(&s_graph);
                s_sel_cable = cid;
                s_patch_pending = false;
            }
            s_ui_dirty = true;
        }
        s_drag_slider_mod = -1;
        s_drag_atten = false;
    }
}

/* ============================================================================
 * WebUI / MIDI Control Mapping
 * ============================================================================ */

enum {
    CTRL_CUTOFF = 600,
    CTRL_RESO,
    CTRL_CV_AMT,
    CTRL_VCO1_TUNE,
    CTRL_VCO2_DET,
    CTRL_LFO1_RATE,
    CTRL_DLY_MIX,
    CTRL_VOLUME,
};

static void on_ctrl(uint16_t id, float val, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    if (id == CTRL_CUTOFF)    s_prm.p[MOD_VCF][0] = val;
    else if (id == CTRL_RESO) s_prm.p[MOD_VCF][1] = val;
    else if (id == CTRL_CV_AMT) s_prm.p[MOD_VCF][2] = val;
    else if (id == CTRL_VCO1_TUNE) s_prm.p[MOD_VCO1][0] = val;
    else if (id == CTRL_VCO2_DET)  s_prm.p[MOD_VCO2][0] = val;
    else if (id == CTRL_LFO1_RATE) s_prm.p[MOD_LFO1][0] = val;
    else if (id == CTRL_DLY_MIX)   s_prm.p[MOD_FXOUT][2] = val;
    else if (id == CTRL_VOLUME)    s_prm.p[MOD_FXOUT][3] = val;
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

    /* Initialize per-voice SVF filters & register 12 semi-modular DSP modules */
    for (int v = 0; v < P26_VOICES; v++) p4_svf_init(&s_voices[v].svf, P26_SR);
    p4_modular_init(&s_graph, P26_VOICES);
    p4_modular_add_module(&s_graph, "MIDI/CLK", true,  0, 3, mod_midi_fn,  NULL);
    p4_modular_add_module(&s_graph, "VCO 1",    true,  3, 3, mod_vco1_fn,  NULL);
    p4_modular_add_module(&s_graph, "VCO 2",    true,  3, 3, mod_vco2_fn,  NULL);
    p4_modular_add_module(&s_graph, "NOISE/SH", false, 2, 3, mod_noise_fn, NULL);
    p4_modular_add_module(&s_graph, "LFO 1",    false, 1, 3, mod_lfo1_fn,  NULL);
    p4_modular_add_module(&s_graph, "LFO 2",    false, 1, 3, mod_lfo2_fn,  NULL);
    p4_modular_add_module(&s_graph, "MIX/RM",   true,  4, 2, mod_mix_fn,   NULL);
    p4_modular_add_module(&s_graph, "VCF",      true,  3, 3, mod_vcf_fn,   NULL);
    p4_modular_add_module(&s_graph, "ENV 1",    true,  1, 2, mod_env1_fn,  NULL);
    p4_modular_add_module(&s_graph, "ENV 2",    true,  1, 2, mod_env2_fn,  NULL);
    p4_modular_add_module(&s_graph, "VCA",      true,  2, 1, mod_vca_fn,   NULL);
    p4_modular_add_module(&s_graph, "FX/OUT",   false, 2, 0, mod_fxout_fn, NULL);
    load_patch(0);
    scan_sd_patches();

    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t sp = {
        .title = "P4-PATCH26",
        .subtitle = "4-VOICE SEMI-MODULAR PATCH SYNTH",
        .version = "VINTAGE CREAM SERIES - LAYER 1",
        .theme = P4_SPLASH_NOVA,
        .accent_col = COL_ORANGE,
        .accent2_col = COL_CREAM,
        .duration_ms = 900,
    };
    p4_splash_show(&sp);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    ESP_ERROR_CHECK(p4_controls_init("P4-PATCH26 Semi-Modular", "layer1_patch26"));
    const struct { uint16_t id; const char *grp; const char *lbl; float def; int16_t cc; } ctrls[] = {
        { CTRL_CUTOFF,    "VCF", "CUTOFF", 0.34f, 74 },
        { CTRL_RESO,      "VCF", "RESO",   0.28f, 71 },
        { CTRL_CV_AMT,    "VCF", "CV AMT", 0.65f, 72 },
        { CTRL_VCO1_TUNE, "VCO", "VCO1",   0.50f, 70 },
        { CTRL_VCO2_DET,  "VCO", "DETUNE", 0.62f, 73 },
        { CTRL_LFO1_RATE, "LFO", "LFO 1",  0.35f, 76 },
        { CTRL_DLY_MIX,   "FX",  "DELAY",  0.28f, 91 },
        { CTRL_VOLUME,    "OUT", "VOLUME", 0.86f, 7  },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_desc_t d = {
            .id = ctrls[i].id, .type = P4_CTRL_POT, .widget = P4_WIDGET_KNOB,
            .group = ctrls[i].grp, .label = ctrls[i].lbl,
            .min = 0, .max = 100, .def = ctrls[i].def,
            .midi_cc = ctrls[i].cc, .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 92, .enable_speaker_pa = true, .render_cb = p26_render,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    ESP_LOGI(TAG, "P4-PATCH26 4-Voice Semi-Modular Synth running!");
    int scope_tick = 0;
    while (1) {
        if (s_toast_ticks > 0) {
            s_toast_ticks--;
            if (s_toast_ticks == 0) s_ui_dirty = true;
        }
        if (s_ui_dirty || (++scope_tick >= 4)) {
            s_ui_dirty = false;
            scope_tick = 0;
            draw_patch26_ui();
        }
        vTaskDelay(pdMS_TO_TICKS(33));
    }
}
