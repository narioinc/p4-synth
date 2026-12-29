/*
 * P4-PRISM — Flagship Dual-Oscillator Spectral & Wavetable Workstation (Layer 1 SDK)
 *
 * Showcases the complete P4-Synth advanced wavetable & UI widget engine:
 *   - Dual independent live-editable 16-frame wavetable oscillators (OSC A + OSC B)
 *     in double-buffered PSRAM (zero-click 64-sample live-edit crossfade)
 *   - Up to 7x Stereo Unison per oscillator + Phase-Locked Sub Osc (up to 90 oscs @ 48 kHz)
 *   - 10 Phase/Amplitude Warp Modes including Cross-Osc Audio-Rate FM/PM (OSC B -> OSC A),
 *     Windowed Hard-Sync, Asymmetric/Pinch Bend, Mirror, PWM, Flip, 2x Wavefold & Quantize
 *   - Full-screen WAVE LAB: Dual-Mode Freehand Pencil + Parametric Wave Sections,
 *     6-Stage Musical Guardrails (SILKY / CRISP / CHIP), 32-Bar FFT Harmonic/Phase Painter,
 *     16-Frame Keyframe Filmstrip, Spectral Morph Fill, and microSD .WAV Export
 *   - 8 Factory Patches, Playable Touch Keyboard + HOLD Drone, ZDF Moog Filter,
 *     BBD Chorus -> Tape Delay -> FDN Reverb -> Comp, and live CPU/SRAM Profiler HUD
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"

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
#include "p4synth/p4_fx.h"
#include "p4synth/p4_modmatrix.h"
#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_wt_ui.h"
#include "p4synth/p4_ui_widgets.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_profiler.h"

static const char *TAG = "p4_prism";

#define PRISM_VOICES 6
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum {
    PAGE_OSC = 0,
    PAGE_WAVELAB,
    PAGE_MODFX,
};

enum {
    MOD_DST_CUTOFF  = 0,
    MOD_DST_MORPH_A = 1,
    MOD_DST_MORPH_B = 2,
    MOD_DST_WARP_A  = 3,
};

enum {
    CTRL_MORPH_A = 0,
    CTRL_WARP_A,
    CTRL_MORPH_B,
    CTRL_WARP_B,
    CTRL_OSC_MIX,
    CTRL_SUB_LVL,
    CTRL_CUTOFF,
    CTRL_RESO,
    CTRL_LFO1_RATE,
    CTRL_LFO1_AMT,
    CTRL_CHORUS,
    CTRL_DELAY,
    CTRL_REVERB,
    CTRL_VOLUME,
};

typedef struct {
    const char       *name;
    uint8_t           bank_a, bank_b;
    float             morph_a, warp_a;
    p4_wt_warp_mode_t wmode_a;
    uint8_t           uni_a;
    float             det_a;
    float             morph_b, warp_b;
    p4_wt_warp_mode_t wmode_b;
    uint8_t           uni_b;
    int8_t            semi_b;
    float             osc_mix;   /* 0=A only .. 0.5=50/50 .. 1=B only */
    float             sub_lvl;
    float             cutoff, reso;
    float             lfo_rate, lfo_amt;
    float             chorus, delay, reverb;
    float             a, d, s, r;
} prism_patch_t;

static const prism_patch_t k_patches[8] = {
    { "PRISM LEAD",    0, 1, 0.28f, 0.62f, P4_WT_WARP_SYNC_WIN,   5, 18.0f, 0.40f, 0.55f, P4_WT_WARP_BEND_PINCH, 3,  0, 0.42f, 0.22f, 0.78f, 0.25f, 0.28f, 0.30f, 0.30f, 0.28f, 0.32f, 0.02f, 0.25f, 0.78f, 0.32f },
    { "FORMANT GROWL", 1, 2, 0.60f, 0.72f, P4_WT_WARP_BEND_PINCH, 5, 22.0f, 0.50f, 0.60f, P4_WT_WARP_MIRROR,     3,-12, 0.45f, 0.40f, 0.66f, 0.48f, 0.42f, 0.55f, 0.22f, 0.18f, 0.20f, 0.01f, 0.30f, 0.80f, 0.22f },
    { "FM CYBER BASS", 0, 2, 0.20f, 0.78f, P4_WT_WARP_FM_PM,      3, 12.0f, 0.35f, 0.50f, P4_WT_WARP_NONE,       1, 12, 0.20f, 0.55f, 0.58f, 0.35f, 0.20f, 0.40f, 0.15f, 0.12f, 0.18f, 0.01f, 0.20f, 0.65f, 0.18f },
    { "HYPER SUPERSAW",0, 0, 0.66f, 0.52f, P4_WT_WARP_BEND,       7, 28.0f, 0.70f, 0.48f, P4_WT_WARP_BEND,       5, 12, 0.45f, 0.25f, 0.85f, 0.18f, 0.18f, 0.15f, 0.48f, 0.30f, 0.42f, 0.03f, 0.30f, 0.85f, 0.45f },
    { "GLASS BELL",    2, 1, 0.45f, 0.70f, P4_WT_WARP_MIRROR,     3,  9.0f, 0.75f, 0.68f, P4_WT_WARP_FOLD,       3, 19, 0.50f, 0.05f, 0.90f, 0.22f, 0.25f, 0.35f, 0.35f, 0.46f, 0.58f, 0.01f, 0.55f, 0.22f, 0.68f },
    { "VOCAL CHOIR",   1, 1, 0.65f, 0.58f, P4_WT_WARP_SYNC_WIN,   7, 16.0f, 0.32f, 0.55f, P4_WT_WARP_BEND,       5,  0, 0.50f, 0.18f, 0.72f, 0.32f, 0.16f, 0.45f, 0.55f, 0.32f, 0.62f, 0.32f, 0.40f, 0.88f, 0.58f },
    { "CHIP ARPEGGIO", 3, 3, 0.18f, 0.64f, P4_WT_WARP_QUANTIZE,   1,  0.0f, 0.52f, 0.60f, P4_WT_WARP_PWM,        1, 12, 0.45f, 0.30f, 0.88f, 0.15f, 0.55f, 0.35f, 0.10f, 0.36f, 0.20f, 0.01f, 0.18f, 0.45f, 0.14f },
    { "DEEP SUB PAD",  0, 1, 0.12f, 0.54f, P4_WT_WARP_FOLD,       5, 20.0f, 0.22f, 0.62f, P4_WT_WARP_SYNC_WIN,   5,-12, 0.48f, 0.48f, 0.52f, 0.28f, 0.12f, 0.50f, 0.42f, 0.38f, 0.64f, 0.40f, 0.50f, 0.90f, 0.68f },
};

/* Core DSP State */
static p4_mpe_alloc_t      s_mpe;
static p4_mod_matrix_t     s_mod;
static p4_wt_editable_t    s_ed_a;
static p4_wt_editable_t    s_ed_b;
static p4_wt_voice_t       s_va[PRISM_VOICES];
static p4_wt_voice_t       s_vb[PRISM_VOICES];
static p4_moog_ladder_t    s_filt_l, s_filt_r;
static p4_chorus_t         s_chorus;
static p4_tape_delay_t     s_delay;
static p4_fdn_reverb_t     s_reverb;
static p4_compressor_t     s_comp;
static p4_profiler_t       s_prof;

typedef struct {
    float level;
    uint8_t stage; /* 0=idle, 1=A, 2=D, 3=S, 4=R */
} prism_env_t;

static prism_env_t s_amp_env[PRISM_VOICES];
static float       s_lfo1_ph = 0.0f;
static float       s_scope_ring[256];
static uint32_t    s_scope_wr = 0;

/* Synth Parameters */
static volatile int   s_patch_idx = 0;
static volatile float s_morph_a   = 0.28f;
static volatile float s_warp_a    = 0.62f;
static volatile int   s_wmode_a   = P4_WT_WARP_SYNC_WIN;
static volatile int   s_uni_a     = 5;
static volatile float s_det_a     = 18.0f;

static volatile float s_morph_b   = 0.40f;
static volatile float s_warp_b    = 0.55f;
static volatile int   s_wmode_b   = P4_WT_WARP_BEND_PINCH;
static volatile int   s_uni_b     = 3;
static volatile int   s_semi_b    = 0;

static volatile float s_osc_mix   = 0.42f;
static volatile float s_sub_lvl   = 0.22f;
static volatile float s_cutoff    = 0.78f;
static volatile float s_reso      = 0.25f;
static volatile float s_lfo1_rate = 0.28f;
static volatile float s_lfo1_amt  = 0.30f;
static volatile float s_chorus_mx = 0.30f;
static volatile float s_delay_mx  = 0.28f;
static volatile float s_rev_mx    = 0.32f;

/* UI State & Widgets */
static int                    s_page        = PAGE_OSC;
static int                    s_lab_target  = 0;    /* 0=OSC A, 1=OSC B */
static volatile bool          s_lab_solo    = true; /* Audition edited osc dry & isolated in WAVE LAB */
static bool                   s_hold_drone  = false;
static int                    s_held_key    = -1;
static int                    s_drag_slider = -1;
static uint8_t                s_shape_idx   = 0;
static uint8_t                s_bank_a_idx  = 0;
static uint8_t                s_bank_b_idx  = 1;

/* Named User Wavetable Library (4 in-PSRAM named banks + /sdcard/wavetables/<NAME>.wav) */
#define PRISM_USER_BANKS 4
typedef struct {
    bool                  used;
    char                  name[12];
    float                *raw_frames; /* 16 * 2048 floats in PSRAM */
    p4_wt_section_list_t  sec_lists[16];
    p4_wt_guard_preset_t  guard_preset;
} prism_user_bank_t;

static prism_user_bank_t s_user_banks[PRISM_USER_BANKS];
static bool              s_save_modal = false;
static int               s_save_slot  = 0;
static char              s_save_name[12] = "MYWAVE01";
static char              s_toast_msg[40] = "";
static int               s_toast_ticks   = 0;
static volatile bool     s_ui_dirty      = true;

static void show_toast(const char *msg)
{
    snprintf(s_toast_msg, sizeof(s_toast_msg), "%s", msg ? msg : "");
    s_toast_ticks = 90; /* ~3 seconds @ 30 FPS */
}

static bool save_user_bank(const p4_wt_editable_t *ed, int slot, const char *name)
{
    if (!ed || !ed->initialized || slot < 0 || slot >= PRISM_USER_BANKS) return false;
    prism_user_bank_t *ub = &s_user_banks[slot];
    if (!ub->raw_frames) {
        ub->raw_frames = (float *)heap_caps_calloc((size_t)ed->bank.num_frames * P4_WT_FRAME_LEN,
                                                   sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!ub->raw_frames) return false;
    }
    memcpy(ub->raw_frames, ed->raw_frames, (size_t)ed->bank.num_frames * P4_WT_FRAME_LEN * sizeof(float));
    memcpy(ub->sec_lists, ed->sec_lists, sizeof(ub->sec_lists));
    ub->guard_preset = ed->guard_preset;
    snprintf(ub->name, sizeof(ub->name), "%s", (name && name[0]) ? name : "MYWAVE");
    ub->used = true;

    /* Also export Serum/Vital-compatible .wav to microSD if mounted */
    mkdir("/sdcard/wavetables", 0755);
    char path[64];
    snprintf(path, sizeof(path), "/sdcard/wavetables/%s.wav", ub->name);
    bool sd_ok = p4_wt_bank_save_sd_wav(&ed->bank, path);

    char msg[40];
    if (sd_ok) snprintf(msg, sizeof(msg), "SAVED SD: %s", ub->name);
    else       snprintf(msg, sizeof(msg), "SAVED U%d: %s", slot + 1, ub->name);
    show_toast(msg);
    return true;
}

static void load_bank_by_index(p4_wt_editable_t *ed, uint8_t idx)
{
    if (!ed || !ed->initialized) return;
    if (idx < 4) {
        p4_wt_editable_load_factory_bank(ed, idx);
    } else {
        int u = (int)idx - 4;
        if (u >= 0 && u < PRISM_USER_BANKS && s_user_banks[u].used && s_user_banks[u].raw_frames) {
            memcpy(ed->raw_frames, s_user_banks[u].raw_frames,
                   (size_t)ed->bank.num_frames * P4_WT_FRAME_LEN * sizeof(float));
            memcpy(ed->sec_lists, s_user_banks[u].sec_lists, sizeof(s_user_banks[u].sec_lists));
            ed->guard_preset = s_user_banks[u].guard_preset;
            p4_wt_guardrails_preset(&ed->guardrails, ed->guard_preset);
            for (uint16_t f = 0; f < ed->bank.num_frames; f++) {
                p4_wt_editable_commit_frame(ed, f);
            }
            p4_wt_editable_sync_harmonics(ed, ed->selected_frame);
        }
    }
}

static uint8_t next_available_bank(uint8_t cur)
{
    for (int step = 1; step <= 4 + PRISM_USER_BANKS; step++) {
        uint8_t cand = (uint8_t)((cur + step) % (4 + PRISM_USER_BANKS));
        if (cand < 4 || s_user_banks[cand - 4].used) return cand;
    }
    return 0;
}

static void bank_label(uint8_t idx, char *out, size_t n)
{
    if (idx < 4) snprintf(out, n, "BNK:%d", (int)idx + 1);
    else if (idx < 4 + PRISM_USER_BANKS && s_user_banks[idx - 4].used)
        snprintf(out, n, "%.8s", s_user_banks[idx - 4].name);
    else snprintf(out, n, "BNK:1");
}

static p4_ui_wt_3d_view_t     s_ui_3d_a;
static p4_ui_wt_3d_view_t     s_ui_3d_b;
static p4_ui_wt_wave_editor_t s_ui_lab_ed;
static p4_ui_wt_harmonics_t   s_ui_lab_harm;
static p4_ui_adsr_t           s_ui_adsr;

static void load_patch(int idx)
{
    idx = ((idx % 8) + 8) % 8;
    s_patch_idx = idx;
    const prism_patch_t *p = &k_patches[idx];

    s_bank_a_idx = p->bank_a;
    s_bank_b_idx = p->bank_b;
    p4_wt_editable_load_factory_bank(&s_ed_a, p->bank_a);
    p4_wt_editable_load_factory_bank(&s_ed_b, p->bank_b);

    s_wmode_a = p->wmode_a; s_uni_a = p->uni_a; s_det_a = p->det_a;
    s_wmode_b = p->wmode_b; s_uni_b = p->uni_b; s_semi_b = p->semi_b;

    s_ui_adsr.a = p->a; s_ui_adsr.d = p->d; s_ui_adsr.s = p->s; s_ui_adsr.r = p->r;

    p4_ctrl_set_value(CTRL_MORPH_A,   p->morph_a,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_WARP_A,    p->warp_a,   P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_MORPH_B,   p->morph_b,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_WARP_B,    p->warp_b,   P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_OSC_MIX,   p->osc_mix,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_SUB_LVL,   p->sub_lvl,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_CUTOFF,    p->cutoff,   P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_RESO,      p->reso,     P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_LFO1_RATE, p->lfo_rate, P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_LFO1_AMT,  p->lfo_amt,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_CHORUS,    p->chorus,   P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_DELAY,     p->delay,    P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_REVERB,    p->reverb,   P4_CTRL_SRC_INTERNAL);
}

static inline IRAM_ATTR float tick_adsr(prism_env_t *e, bool gate, float a_inc, float d_coef, float sus, float r_coef)
{
    if (!gate && e->stage != 0 && e->stage != 4) e->stage = 4;
    if (e->stage == 1) {
        e->level += a_inc;
        if (e->level >= 1.0f) { e->level = 1.0f; e->stage = 2; }
    } else if (e->stage == 2) {
        e->level = sus + (e->level - sus) * d_coef;
        if (e->level <= sus + 0.002f) { e->level = sus; e->stage = 3; }
    } else if (e->stage == 3) {
        e->level = sus;
    } else if (e->stage == 4) {
        e->level *= r_coef;
        if (e->level < 0.0005f) { e->level = 0.0f; e->stage = 0; }
    }
    return e->level;
}

static void IRAM_ATTR prism_render(float *out_l, float *out_r, size_t nframes,
                                   const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    uint64_t t_start = (uint64_t)esp_timer_get_time();
    static uint32_t rng = 0xCAFEBABEu;

    for (size_t e = 0; e < num_events; e++) {
        int vi = p4_mpe_handle_event(&s_mpe, &events[e]);
        if (events[e].type == P4_EVT_NOTE_ON && vi >= 0) {
            float f = p4_mpe_voice_freq_hz(&s_mpe, (uint8_t)vi);
            rng = rng * 1664525u + 1013904223u;
            p4_wt_voice_note_on(&s_va[vi], f, rng);
            p4_wt_voice_note_on(&s_vb[vi], f, rng ^ 0x5A5A5A5Au);
            s_amp_env[vi].stage = 1;
        }
    }

    /* Block-rate LFO1 & 16-slot Modulation Matrix */
    float lr = s_lfo1_rate;
    float lfo_hz = 0.08f + lr * lr * 12.0f;
    s_lfo1_ph += (lfo_hz * (float)nframes) * (1.0f / 48000.0f);
    if (s_lfo1_ph >= 1.0f) s_lfo1_ph -= 1.0f;
    float lfo_v = p4_fast_sin_turns(s_lfo1_ph);
    p4_mod_set_source(&s_mod, P4_MOD_SRC_LFO1, lfo_v);
    p4_mod_set_slot(&s_mod, 0, P4_MOD_SRC_LFO1, MOD_DST_MORPH_A, s_lfo1_amt * 0.42f);
    p4_mod_set_slot(&s_mod, 1, P4_MOD_SRC_LFO1, MOD_DST_CUTOFF,  s_lfo1_amt * 0.35f);
    p4_mod_set_slot(&s_mod, 2, P4_MOD_SRC_LFO1, MOD_DST_MORPH_B, -s_lfo1_amt * 0.32f);
    p4_mod_process(&s_mod);

    static float sm_ma = 0.28f, sm_wa = 0.62f, sm_mb = 0.40f, sm_wb = 0.55f;
    static float sm_cut = 0.78f, sm_res = 0.25f;
    const bool solo_lab = (s_page == PAGE_WAVELAB && s_lab_solo);
    const bool solo_a   = (solo_lab && s_lab_target == 0);
    const bool solo_b   = (solo_lab && s_lab_target == 1);

    float tgt_ma = solo_lab ? s_morph_a : p4_mod_get_dest(&s_mod, MOD_DST_MORPH_A, s_morph_a);
    float tgt_mb = solo_lab ? s_morph_b : p4_mod_get_dest(&s_mod, MOD_DST_MORPH_B, s_morph_b);
    float tgt_cut = solo_lab ? 1.0f : p4_mod_get_dest(&s_mod, MOD_DST_CUTOFF, s_cutoff);
    sm_ma  += 0.20f * (tgt_ma - sm_ma);
    sm_mb  += 0.20f * (tgt_mb - sm_mb);
    sm_wa  += 0.14f * (s_warp_a - sm_wa);
    sm_wb  += 0.14f * (s_warp_b - sm_wb);
    sm_cut += 0.16f * (tgt_cut - sm_cut);
    sm_res += 0.12f * ((solo_lab ? 0.05f : s_reso * 0.76f) - sm_res);

    float cut_hz = 110.0f * p4_fast_exp2f(sm_cut * 6.8f); /* 110 Hz .. 12.2 kHz */
    p4_moog_set(&s_filt_l, cut_hz, sm_res, 1.12f);
    p4_moog_set(&s_filt_r, cut_hz, sm_res, 1.12f);
    p4_chorus_set(&s_chorus, 0.48f, 3.0f, s_chorus_mx * 0.78f);
    p4_tape_delay_set(&s_delay, 340.0f, 0.42f, s_delay_mx * 0.62f, 0.20f);
    p4_fdn_reverb_set(&s_reverb, 0.78f, 0.36f, s_rev_mx * 0.68f);

    /* ADSR rates computed once per block */
    float a_inc  = 1.0f / (48.0f + s_ui_adsr.a * s_ui_adsr.a * 48000.0f);
    float d_coef = p4_fast_exp2f(-1.0f / (120.0f + s_ui_adsr.d * s_ui_adsr.d * 36000.0f));
    float sus    = s_ui_adsr.s;
    float r_coef = p4_fast_exp2f(-1.0f / (180.0f + s_ui_adsr.r * s_ui_adsr.r * 52000.0f));

    static DRAM_ATTR float al[P4_AUDIO_MAX_BLOCK_FRAMES], ar[P4_AUDIO_MAX_BLOCK_FRAMES];
    static DRAM_ATTR float bl[P4_AUDIO_MAX_BLOCK_FRAMES], br[P4_AUDIO_MAX_BLOCK_FRAMES];
    static DRAM_ATTR float fm_bus[P4_AUDIO_MAX_BLOCK_FRAMES];

    memset(out_l, 0, nframes * sizeof(float));
    memset(out_r, 0, nframes * sizeof(float));

    int active_cnt = 0;
    for (int v = 0; v < PRISM_VOICES; v++) {
        if (s_mpe.voices[v].active || s_amp_env[v].stage != 0) active_cnt++;
    }
    float v_scale = (active_cnt > 1) ? (0.48f / sqrtf((float)active_cnt)) : 0.48f;
    float gain_a  = solo_b ? 0.0f : (solo_a ? 1.0f : (1.0f - s_osc_mix * 0.85f));
    float gain_b  = solo_a ? 0.0f : (solo_b ? 1.0f : s_osc_mix);
    float semi_b_ratio = solo_b ? 1.0f : p4_fast_exp2f((float)s_semi_b * (1.0f / 12.0f));
    p4_wt_warp_mode_t wma = solo_a ? P4_WT_WARP_NONE : (p4_wt_warp_mode_t)(s_wmode_a % P4_WT_WARP_COUNT);
    p4_wt_warp_mode_t wmb = solo_b ? P4_WT_WARP_NONE : (p4_wt_warp_mode_t)(s_wmode_b % P4_WT_WARP_COUNT);
    bool do_fm_b_to_a = (!solo_lab && wma == P4_WT_WARP_FM_PM);

    for (int v = 0; v < PRISM_VOICES; v++) {
        p4_mpe_voice_t *mv = &s_mpe.voices[v];
        if (!mv->active && s_amp_env[v].stage == 0) continue;

        float f = p4_mpe_voice_freq_hz(&s_mpe, (uint8_t)v);

        /* Render OSC B first so its output can drive audio-rate FM/PM into OSC A! */
        if (gain_b > 0.001f || do_fm_b_to_a) {
            s_vb[v].morph     = sm_mb;
            s_vb[v].warp      = sm_wb * 2.0f - 1.0f;
            s_vb[v].warp_mode = wmb;
            p4_wt_voice_set_unison(&s_vb[v], solo_b ? 1 : (uint8_t)s_uni_b, s_det_a * 0.85f, P4_WT_DETUNE_SUPER, 0.85f, 0.82f);
            p4_wt_voice_process_block(&s_vb[v], f * semi_b_ratio, NULL, bl, br, nframes, false);
        } else {
            memset(bl, 0, nframes * sizeof(float));
            memset(br, 0, nframes * sizeof(float));
        }

        if (do_fm_b_to_a) {
            for (size_t i = 0; i < nframes; i++) fm_bus[i] = 0.5f * (bl[i] + br[i]);
        }

        /* Render OSC A + Phase-Locked Sub */
        if (gain_a > 0.001f) {
            s_va[v].morph     = sm_ma;
            s_va[v].warp      = sm_wa * 2.0f - 1.0f;
            s_va[v].warp_mode = wma;
            s_va[v].sub_shape = (!solo_lab && s_sub_lvl > 0.02f) ? P4_WT_SUB_SINE : P4_WT_SUB_OFF;
            s_va[v].sub_octave = -1;
            s_va[v].sub_level = solo_lab ? 0.0f : (s_sub_lvl * 0.75f);
            p4_wt_voice_set_unison(&s_va[v], solo_a ? 1 : (uint8_t)s_uni_a, s_det_a, P4_WT_DETUNE_SUPER, 0.85f, 0.85f);
            p4_wt_voice_process_block(&s_va[v], f, do_fm_b_to_a ? fm_bus : NULL, al, ar, nframes, false);
        } else {
            memset(al, 0, nframes * sizeof(float));
            memset(ar, 0, nframes * sizeof(float));
        }

        for (size_t i = 0; i < nframes; i++) {
            float env = tick_adsr(&s_amp_env[v], mv->gate, a_inc, d_coef, sus, r_coef);
            if (s_amp_env[v].stage == 0) { mv->active = false; break; }
            float g = env * mv->velocity * v_scale;
            out_l[i] += (al[i] * gain_a + bl[i] * gain_b) * g;
            out_r[i] += (ar[i] * gain_a + br[i] * gain_b) * g;
        }
    }

    if (!solo_lab) {
        for (size_t i = 0; i < nframes; i++) {
            out_l[i] = p4_moog_process(&s_filt_l, out_l[i]);
            out_r[i] = p4_moog_process(&s_filt_r, out_r[i]);
        }
        p4_chorus_process_block(&s_chorus, out_l, out_r, nframes);
        p4_tape_delay_process_block(&s_delay, out_l, out_r, nframes);
        p4_fdn_reverb_process_block(&s_reverb, out_l, out_r, nframes);
    }
    p4_comp_process_block(&s_comp, out_l, out_r, nframes);

    for (size_t i = 0; i < nframes; i++) {
        s_scope_ring[s_scope_wr] = 0.5f * (out_l[i] + out_r[i]);
        s_scope_wr = (s_scope_wr + 1u) & 255u;
    }

    uint32_t elapsed = (uint32_t)((uint64_t)esp_timer_get_time() - t_start);
    p4_profiler_commit_block(&s_prof, elapsed);
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    s_ui_dirty = true;
    switch (id) {
        case CTRL_MORPH_A:   s_morph_a   = v; break;
        case CTRL_WARP_A:    s_warp_a    = v; break;
        case CTRL_MORPH_B:   s_morph_b   = v; break;
        case CTRL_WARP_B:    s_warp_b    = v; break;
        case CTRL_OSC_MIX:   s_osc_mix   = v; break;
        case CTRL_SUB_LVL:   s_sub_lvl   = v; break;
        case CTRL_CUTOFF:    s_cutoff    = v; break;
        case CTRL_RESO:      s_reso      = v; break;
        case CTRL_LFO1_RATE: s_lfo1_rate = v; break;
        case CTRL_LFO1_AMT:  s_lfo1_amt  = v; break;
        case CTRL_CHORUS:    s_chorus_mx = v; break;
        case CTRL_DELAY:     s_delay_mx  = v; break;
        case CTRL_REVERB:    s_rev_mx    = v; break;
        case CTRL_VOLUME:    p4_audio_set_volume((uint8_t)(v * 100.0f)); break;
        default: break;
    }
}

static void post_note(uint8_t note, bool on)
{
    p4_event_t ev = {
        .type = on ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
        .channel = 0,
        .id = note,
        .value = on ? 0.85f : 0.0f,
    };
    p4_audio_post_event(&ev);
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;
    s_ui_dirty = true;

    if (p4_display_width() >= 1000) {
        if (p4_settings_handle_touch(ev, NULL)) return;

        /* On-Screen Save-As Naming Modal (if open) */
        if (s_save_modal) {
            if (ev->type != P4_TOUCH_DOWN) return;
            /* Slot buttons U1..U4 (x=280 + s*110, y=214, w=96, h=42) */
            for (int s = 0; s < PRISM_USER_BANKS; s++) {
                if (p4_touch_in_rect(ev, 280 + s * 110, 214, 96, 42)) {
                    s_save_slot = s;
                    if (s_user_banks[s].used) snprintf(s_save_name, sizeof(s_save_name), "%s", s_user_banks[s].name);
                    else snprintf(s_save_name, sizeof(s_save_name), "MYWAVE0%d", s + 1);
                    return;
                }
            }
            /* 37-key on-screen A-Z / 0-9 / _ grid (10 cols x 4 rows, x=240..1040, y=274..498) */
            static const char *k_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
            for (int i = 0; i < 37; i++) {
                int r = i / 10, c = i % 10;
                int kx = 240 + c * 80, ky = 274 + r * 56;
                if (p4_touch_in_rect(ev, kx, ky, 72, 48)) {
                    size_t len = strlen(s_save_name);
                    if (len < 10) { s_save_name[len] = k_chars[i]; s_save_name[len + 1] = '\0'; }
                    return;
                }
            }
            /* BKSP (x=800, y=442, w=152, h=48) */
            if (p4_touch_in_rect(ev, 800, 442, 152, 48)) {
                size_t len = strlen(s_save_name);
                if (len > 0) s_save_name[len - 1] = '\0';
                return;
            }
            /* CANCEL (x=240, y=520, w=240, h=54) & SAVE (x=792, y=520, w=240, h=54) */
            if (p4_touch_in_rect(ev, 240, 520, 240, 54)) { s_save_modal = false; return; }
            if (p4_touch_in_rect(ev, 792, 520, 240, 54)) {
                p4_wt_editable_t *ed = (s_lab_target == 0) ? &s_ed_a : &s_ed_b;
                save_user_bank(ed, s_save_slot, s_save_name);
                if (s_lab_target == 0) s_bank_a_idx = (uint8_t)(4 + s_save_slot);
                else                   s_bank_b_idx = (uint8_t)(4 + s_save_slot);
                s_save_modal = false;
                return;
            }
            return;
        }

        /* Top Navigation Bar (y=0..62) */
        if (ev->type == P4_TOUCH_DOWN && ev->y < 62) {
            if (p4_touch_in_rect(ev, 240, 8, 150, 46)) { s_page = PAGE_OSC;     return; }
            if (p4_touch_in_rect(ev, 398, 8, 150, 46)) {
                s_page = PAGE_WAVELAB;
                p4_wt_editable_t *ed = (s_lab_target == 0) ? &s_ed_a : &s_ed_b;
                float m = (float)ed->selected_frame / (float)(ed->bank.num_frames - 1u);
                p4_ctrl_set_value((s_lab_target == 0) ? CTRL_MORPH_A : CTRL_MORPH_B, m, P4_CTRL_SRC_HARDWARE);
                return;
            }
            if (p4_touch_in_rect(ev, 556, 8, 150, 46)) { s_page = PAGE_MODFX;   return; }
            if (p4_touch_in_rect(ev, 730, 8, 48,  46)) { load_patch(s_patch_idx - 1); return; }
            if (p4_touch_in_rect(ev, 1004,8, 48,  46)) { load_patch(s_patch_idx + 1); return; }
            if (p4_touch_in_rect(ev, 1060,8, 84,  46)) {
                s_hold_drone = !s_hold_drone;
                post_note(48, s_hold_drone); /* C3 drone for hands-free wave drawing */
                post_note(55, s_hold_drone); /* G3 fifth */
                return;
            }
            if (p4_touch_in_rect(ev, 1152, 8, 112, 46)) { p4_settings_open(); return; }
            return;
        }

        if (s_page == PAGE_OSC) {
            static const uint16_t osc_sl_ids[6] = {
                CTRL_OSC_MIX, CTRL_SUB_LVL, CTRL_CUTOFF, CTRL_RESO, CTRL_LFO1_AMT, CTRL_REVERB
            };
            if (ev->type == P4_TOUCH_DOWN) {
                s_drag_slider = -1;
                /* OSC A quick buttons (y=360..404) */
                if (p4_touch_in_rect(ev, 20,  360, 118, 44)) { s_wmode_a = (s_wmode_a + 1) % P4_WT_WARP_COUNT; return; }
                if (p4_touch_in_rect(ev, 144, 360, 96,  44)) { s_uni_a = (s_uni_a % P4_WT_MAX_UNISON) + 1; return; }
                if (p4_touch_in_rect(ev, 246, 360, 100, 44)) { s_bank_a_idx = next_available_bank(s_bank_a_idx); load_bank_by_index(&s_ed_a, s_bank_a_idx); return; }
                if (p4_touch_in_rect(ev, 352, 360, 88,  44)) { s_lab_target = 0; s_page = PAGE_WAVELAB; return; }

                /* OSC B quick buttons (y=360..404) */
                if (p4_touch_in_rect(ev, 460, 360, 118, 44)) { s_wmode_b = (s_wmode_b + 1) % P4_WT_WARP_COUNT; return; }
                if (p4_touch_in_rect(ev, 584, 360, 96,  44)) { s_uni_b = (s_uni_b % P4_WT_MAX_UNISON) + 1; return; }
                if (p4_touch_in_rect(ev, 686, 360, 100, 44)) { s_bank_b_idx = next_available_bank(s_bank_b_idx); load_bank_by_index(&s_ed_b, s_bank_b_idx); return; }
                if (p4_touch_in_rect(ev, 792, 360, 88,  44)) { s_lab_target = 1; s_page = PAGE_WAVELAB; return; }

                /* Right 6 sliders (x=900..1260, y=76 + i*72) */
                if (ev->x >= 900 && ev->x <= 1260 && ev->y >= 76 && ev->y < 508) {
                    int idx = (ev->y - 76) / 72;
                    if (idx >= 0 && idx < 6) {
                        s_drag_slider = idx;
                        p4_ctrl_set_value(osc_sl_ids[idx], p4_touch_slider_norm(ev->x, 900, 360), P4_CTRL_SRC_HARDWARE);
                        return;
                    }
                }
                /* Playable Touch Keyboard (y=526..704, 14 keys C3..B4) */
                if (ev->y >= 526 && ev->y <= 704 && ev->x >= 20 && ev->x < 1260) {
                    static const uint8_t k_scale[14] = { 48,50,52,53,55,57,59,60,62,64,65,67,69,71 };
                    int k = ((ev->x - 20) * 14) / 1240;
                    if (k >= 0 && k < 14) { s_held_key = k_scale[k]; post_note((uint8_t)s_held_key, true); return; }
                }
            }
            if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
                s_drag_slider = -1;
                if (s_held_key >= 0) { post_note((uint8_t)s_held_key, false); s_held_key = -1; }
            }
            if (s_drag_slider >= 0 && ev->type == P4_TOUCH_MOVE) {
                p4_ctrl_set_value(osc_sl_ids[s_drag_slider], p4_touch_slider_norm(ev->x, 900, 360), P4_CTRL_SRC_HARDWARE);
                return;
            }
            if (p4_ui_wt_3d_touch(&s_ui_3d_a, ev)) {
                p4_ctrl_set_value(CTRL_MORPH_A, s_ui_3d_a.morph, P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(CTRL_WARP_A, (s_ui_3d_a.warp + 1.0f) * 0.5f, P4_CTRL_SRC_HARDWARE);
            }
            if (p4_ui_wt_3d_touch(&s_ui_3d_b, ev)) {
                p4_ctrl_set_value(CTRL_MORPH_B, s_ui_3d_b.morph, P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(CTRL_WARP_B, (s_ui_3d_b.warp + 1.0f) * 0.5f, P4_CTRL_SRC_HARDWARE);
            }
        } else if (s_page == PAGE_WAVELAB) {
            p4_wt_editable_t *ed = (s_lab_target == 0) ? &s_ed_a : &s_ed_b;
            uint16_t morph_cid = (s_lab_target == 0) ? CTRL_MORPH_A : CTRL_MORPH_B;
            if (ev->type == P4_TOUCH_DOWN) {
                /* Toolbar Row (y=72..114) */
                if (p4_touch_in_rect(ev, 20,  72, 104, 42)) { s_lab_target ^= 1; return; }
                if (p4_touch_in_rect(ev, 130, 72, 92,  42)) { s_lab_solo = !s_lab_solo; return; }
                if (p4_touch_in_rect(ev, 228, 72, 126, 42)) {
                    s_ui_lab_ed.mode = (s_ui_lab_ed.mode == P4_WT_EDIT_FREEHAND) ? P4_WT_EDIT_SECTIONS : P4_WT_EDIT_FREEHAND;
                    return;
                }
                if (p4_touch_in_rect(ev, 360, 72, 118, 42)) {
                    p4_wt_guard_preset_t ng = (p4_wt_guard_preset_t)(((int)ed->guard_preset + 1) % 3);
                    p4_wt_editable_set_guard_preset(ed, ng);
                    return;
                }
                if (p4_touch_in_rect(ev, 484, 72, 110, 42)) {
                    s_shape_idx = (uint8_t)((s_shape_idx + 1u) % P4_WT_PRESET_COUNT);
                    p4_wt_editable_load_preset(ed, ed->selected_frame, (p4_wt_section_preset_t)s_shape_idx);
                    p4_ctrl_set_value(morph_cid, (float)ed->selected_frame / (float)(ed->bank.num_frames - 1u), P4_CTRL_SRC_HARDWARE);
                    return;
                }
                if (p4_touch_in_rect(ev, 600, 72, 110, 42)) { p4_ui_wt_editor_cycle_sec_type(&s_ui_lab_ed, ed); return; }
                if (p4_touch_in_rect(ev, 716, 72, 110, 42)) { p4_ui_wt_editor_split_section(&s_ui_lab_ed, ed); return; }
                if (p4_touch_in_rect(ev, 832, 72, 146, 42)) {
                    p4_wt_editable_morph_fill(ed, 0, ed->bank.num_frames - 1u, true);
                    show_toast("SPECTRAL MORPH F1 -> F16");
                    return;
                }
                if (p4_touch_in_rect(ev, 984, 72, 126, 42)) {
                    p4_wt_editable_morph_fill(ed, 0, ed->bank.num_frames - 1u, false);
                    show_toast("XFADE MORPH F1 -> F16");
                    return;
                }
                if (p4_touch_in_rect(ev, 1116,72, 144, 42)) {
                    s_save_modal = true;
                    return;
                }
                /* Keyframe Filmstrip (y=654..706) */
                p4_ui_rect_t film = { 20, 654, 1240, 52 };
                if (p4_ui_wt_touch_filmstrip(film, ed, ev) >= 0) {
                    float m = (float)ed->selected_frame / (float)(ed->bank.num_frames - 1u);
                    p4_ctrl_set_value(morph_cid, m, P4_CTRL_SRC_HARDWARE);
                    return;
                }
            }
            bool ed_chg = p4_ui_wt_editor_touch(&s_ui_lab_ed, ed, ev);
            bool hm_chg = p4_ui_wt_harmonics_touch(&s_ui_lab_harm, ed, ev);
            if (ed_chg || hm_chg) {
                /* Auto-snap Morph so user immediately hears the exact frame being drawn! */
                float m = (float)ed->selected_frame / (float)(ed->bank.num_frames - 1u);
                p4_ctrl_set_value(morph_cid, m, P4_CTRL_SRC_HARDWARE);
            }
        } else if (s_page == PAGE_MODFX) {
            static const uint16_t fx_ids[6] = {
                CTRL_LFO1_RATE, CTRL_LFO1_AMT, CTRL_CHORUS, CTRL_DELAY, CTRL_REVERB, CTRL_VOLUME
            };
            bool pressed = (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE);
            p4_ui_touch_adsr(&s_ui_adsr, ev->x, ev->y, pressed);
            if (ev->type == P4_TOUCH_DOWN) {
                s_drag_slider = -1;
                if (ev->x >= 680 && ev->x <= 1256 && ev->y >= 88 && ev->y < 640) {
                    int idx = (ev->y - 88) / 92;
                    if (idx >= 0 && idx < 6) {
                        s_drag_slider = idx;
                        p4_ctrl_set_value(fx_ids[idx], p4_touch_slider_norm(ev->x, 680, 576), P4_CTRL_SRC_HARDWARE);
                    }
                }
            } else if (ev->type == P4_TOUCH_MOVE && s_drag_slider >= 0) {
                p4_ctrl_set_value(fx_ids[s_drag_slider], p4_touch_slider_norm(ev->x, 680, 576), P4_CTRL_SRC_HARDWARE);
            } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
                s_drag_slider = -1;
            }
        }
        return;
    }

    /* Compact 240x240 WebUI Touch */
    if (ev->type == P4_TOUCH_TAP && ev->y < 24) {
        s_page = (s_page + 1) % 2;
        return;
    }
    if (s_page == PAGE_WAVELAB) p4_ui_wt_editor_touch(&s_ui_lab_ed, &s_ed_a, ev);
    else if (p4_ui_wt_3d_touch(&s_ui_3d_a, ev)) {
        p4_ctrl_set_value(CTRL_MORPH_A, s_ui_3d_a.morph, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(CTRL_WARP_A, (s_ui_3d_a.warp + 1.0f) * 0.5f, P4_CTRL_SRC_HARDWARE);
    }
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    if (ev->type == P4_EVT_CC) p4_controls_handle_midi_cc((uint8_t)ev->id, ev->value);
    else p4_audio_post_event(ev);
}

static void draw_btn(int x, int y, int w, int h, const char *txt, uint16_t bg, uint16_t fg, uint16_t brd, int scale)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, brd);
    int tw = (int)strlen(txt) * 6 * scale;
    p4_gfx_text(x + (w - tw) / 2, y + (h - 8 * scale) / 2, txt, fg, bg, scale);
}

static void draw_slider(int x, int y, int w, int h, const char *lbl, float val, uint16_t col,
                        uint16_t bg, uint16_t hdr, uint16_t brd, uint16_t white)
{
    val = (val < 0.0f) ? 0.0f : ((val > 1.0f) ? 1.0f : val);
    char vs[12];
    snprintf(vs, sizeof(vs), "%3d%%", (int)(val * 100.0f));
    p4_gfx_text(x, y, lbl, white, bg, 2);
    p4_gfx_text(x + w - (int)strlen(vs) * 12, y, vs, col, bg, 2);
    p4_gfx_fill_rect(x, y + 20, w, h - 20, hdr);
    int fw = (int)(val * (float)(w - 4));
    if (fw > 0) p4_gfx_fill_rect(x + 2, y + 22, fw, h - 24, col);
    p4_gfx_rect(x, y + 20, w, h - 20, brd);
}

static void draw_ui(void)
{
    uint16_t bg     = p4_rgb565(6, 10, 20);
    uint16_t hdr    = p4_rgb565(15, 23, 42);
    uint16_t pan2   = p4_rgb565(26, 38, 64);
    uint16_t brd    = p4_rgb565(48, 70, 112);
    uint16_t cyan   = p4_rgb565(56, 189, 248);
    uint16_t amber  = p4_rgb565(251, 191, 36);
    uint16_t violet = p4_rgb565(167, 139, 250);
    uint16_t green  = p4_rgb565(52, 211, 153);
    uint16_t red    = p4_rgb565(244, 63, 94);
    uint16_t white  = p4_rgb565(241, 245, 249);

    if (p4_display_width() >= 1000) {
        p4_settings_theme_t sth = {
            .synth_title = "P4-PRISM", .bg = bg, .panel = hdr, .panel2 = pan2,
            .border = brd, .accent = cyan, .accent2 = violet,
            .text = white, .text_on_accent = bg, .muted = amber, .danger = red, .on_panic = NULL,
        };
        if (p4_settings_is_open()) { p4_settings_draw(&sth); return; }

        p4_gfx_clear(bg);
        p4_gfx_fill_rect(0, 0, 1280, 62, hdr);
        p4_gfx_fill_rect(0, 61, 1280, 2, violet);
        p4_gfx_text(18, 18, "P4-PRISM", cyan, hdr, 3);

        draw_btn(240, 8, 150, 46, "OSC / 3D", s_page == PAGE_OSC ? cyan : pan2, s_page == PAGE_OSC ? bg : white, brd, 2);
        draw_btn(398, 8, 150, 46, "WAVE LAB", s_page == PAGE_WAVELAB ? amber : pan2, s_page == PAGE_WAVELAB ? bg : white, brd, 2);
        draw_btn(556, 8, 150, 46, "MOD & FX", s_page == PAGE_MODFX ? violet : pan2, s_page == PAGE_MODFX ? bg : white, brd, 2);

        draw_btn(730, 8, 48, 46, "<", pan2, white, brd, 2);
        draw_btn(782, 8, 218, 46, k_patches[s_patch_idx].name, bg, amber, brd, 2);
        draw_btn(1004,8, 48, 46, ">", pan2, white, brd, 2);
        draw_btn(1060,8, 84, 46, "HOLD", s_hold_drone ? green : pan2, s_hold_drone ? bg : white, green, 2);
        p4_settings_draw_button(1152, 8, 112, 46, &sth);

        if (s_page == PAGE_OSC) {
            /* Dual 3D Wavetable Viewers */
            s_ui_3d_a.morph     = s_morph_a;
            s_ui_3d_a.warp      = s_warp_a * 2.0f - 1.0f;
            s_ui_3d_a.warp_mode = (p4_wt_warp_mode_t)s_wmode_a;
            s_ui_3d_b.morph     = s_morph_b;
            s_ui_3d_b.warp      = s_warp_b * 2.0f - 1.0f;
            s_ui_3d_b.warp_mode = (p4_wt_warp_mode_t)s_wmode_b;

            p4_ui_wt_3d_draw(&s_ui_3d_a, &s_ed_a.bank);
            p4_ui_wt_3d_draw(&s_ui_3d_b, &s_ed_b.bank);

            char ua[16], ub[16], ba[16], bb[16];
            snprintf(ua, sizeof(ua), "UNI:%d", s_uni_a);
            snprintf(ub, sizeof(ub), "UNI:%d", s_uni_b);
            bank_label(s_bank_a_idx, ba, sizeof(ba));
            bank_label(s_bank_b_idx, bb, sizeof(bb));

            draw_btn(20,  360, 118, 44, p4_wt_warp_name((p4_wt_warp_mode_t)s_wmode_a), pan2, cyan, cyan, 1);
            draw_btn(144, 360, 96,  44, ua, pan2, green, brd, 2);
            draw_btn(246, 360, 100, 44, ba, pan2, amber, brd, (strlen(ba) > 6) ? 1 : 2);
            draw_btn(352, 360, 88,  44, "EDIT", amber, bg, white, 2);

            draw_btn(460, 360, 118, 44, p4_wt_warp_name((p4_wt_warp_mode_t)s_wmode_b), pan2, violet, violet, 1);
            draw_btn(584, 360, 96,  44, ub, pan2, green, brd, 2);
            draw_btn(686, 360, 100, 44, bb, pan2, amber, brd, (strlen(bb) > 6) ? 1 : 2);
            draw_btn(792, 360, 88,  44, "EDIT", violet, bg, white, 2);

            /* Dual Live Post-Warp Scopes + Profiler HUD (y=414..512) */
            p4_ui_wt_draw_warp_scope((p4_ui_rect_t){ 20,  414, 280, 96 }, &s_ed_a.bank, s_morph_a, (p4_wt_warp_mode_t)s_wmode_a, s_warp_a * 2.0f - 1.0f, NULL);
            p4_ui_wt_draw_warp_scope((p4_ui_rect_t){ 310, 414, 280, 96 }, &s_ed_b.bank, s_morph_b, (p4_wt_warp_mode_t)s_wmode_b, s_warp_b * 2.0f - 1.0f, NULL);
            p4_ui_draw_scope((p4_ui_rect_t){ 600, 414, 280, 96 }, s_scope_ring, 256, green);

            char hud[64];
            p4_profiler_format_hud(&s_prof, hud, sizeof(hud));
            p4_gfx_text(606, 420, hud, amber, bg, 1);

            /* Right 6 Mix/Filter/FX Sliders */
            static const uint16_t osc_sl_ids[6] = {
                CTRL_OSC_MIX, CTRL_SUB_LVL, CTRL_CUTOFF, CTRL_RESO, CTRL_LFO1_AMT, CTRL_REVERB
            };
            static const char *osc_lbls[6] = { "OSC A/B MIX", "SUB LEVEL", "MOOG CUTOFF", "MOOG RESO", "LFO1 DEPTH", "FDN REVERB" };
            const uint16_t osc_cols[6] = { violet, green, cyan, red, amber, green };
            for (int i = 0; i < 6; i++) {
                draw_slider(900, 76 + i * 72, 360, 62, osc_lbls[i], p4_ctrl_get_value(osc_sl_ids[i]),
                            osc_cols[i], bg, hdr, brd, white);
            }

            /* Bottom Playable 14-Key Touch Keyboard (y=526..704) */
            static const char *k_names[14] = { "C3","D3","E3","F3","G3","A3","B3","C4","D4","E4","F4","G4","A4","B4" };
            static const uint8_t k_notes[14] = { 48,50,52,53,55,57,59,60,62,64,65,67,69,71 };
            int kw = 1240 / 14;
            for (int k = 0; k < 14; k++) {
                int kx = 20 + k * kw;
                bool active = (s_held_key == k_notes[k]);
                uint16_t kb = active ? cyan : ((k % 7 == 0) ? pan2 : hdr);
                draw_btn(kx + 2, 526, kw - 4, 178, k_names[k], kb, active ? bg : white, brd, 2);
            }
        } else if (s_page == PAGE_WAVELAB) {
            p4_wt_editable_t *ed = (s_lab_target == 0) ? &s_ed_a : &s_ed_b;
            char gtxt[20];
            snprintf(gtxt, sizeof(gtxt), "GRD:%s", p4_wt_guard_name(ed->guard_preset));
            draw_btn(20,  72, 104, 42, s_lab_target == 0 ? "TGT:OSC A" : "TGT:OSC B", s_lab_target == 0 ? cyan : violet, bg, white, 1);
            bool solo = s_lab_solo;
            draw_btn(130, 72, 92,  42, solo ? "SOLO:ON" : "SOLO:OFF", solo ? green : pan2, solo ? bg : white, green, 1);
            draw_btn(228, 72, 126, 42, s_ui_lab_ed.mode == P4_WT_EDIT_SECTIONS ? "MODE:SECTIONS" : "MODE:FREEHAND", amber, bg, white, 1);
            draw_btn(360, 72, 118, 42, gtxt, pan2, green, green, 1);
            draw_btn(484, 72, 110, 42, "SHAPE +", pan2, amber, brd, 1);
            draw_btn(600, 72, 110, 42, "SEC TYPE", pan2, violet, brd, 1);
            draw_btn(716, 72, 110, 42, "SPLIT SEC", pan2, white, brd, 1);
            draw_btn(832, 72, 146, 42, "SPECTRAL FILL", cyan, bg, white, 1);
            draw_btn(984, 72, 126, 42, "XFADE FILL", pan2, cyan, brd, 1);
            draw_btn(1116,72, 144, 42, "SAVE AS...", pan2, green, green, 1);

            p4_ui_wt_editor_draw(&s_ui_lab_ed, ed);
            p4_ui_wt_harmonics_draw(&s_ui_lab_harm, ed);
            p4_ui_wt_draw_filmstrip((p4_ui_rect_t){ 20, 654, 1240, 52 }, ed,
                                    (s_lab_target == 0) ? s_morph_a : s_morph_b, NULL);

            /* On-Screen Save-As Naming Dialog */
            if (s_save_modal) {
                p4_gfx_fill_rect(210, 124, 860, 474, hdr);
                p4_gfx_rect(210, 124, 860, 474, cyan);
                p4_gfx_text(240, 140, "SAVE WAVETABLE (USER SLOT + /sdcard/wavetables/)", amber, hdr, 2);

                /* Name Preview Box */
                char nbox[24];
                snprintf(nbox, sizeof(nbox), "%s_", s_save_name);
                draw_btn(240, 168, 800, 38, nbox, bg, cyan, cyan, 2);

                /* User Slots U1..U4 */
                for (int s = 0; s < PRISM_USER_BANKS; s++) {
                    char sl[16];
                    if (s_user_banks[s].used) snprintf(sl, sizeof(sl), "U%d:%.5s", s + 1, s_user_banks[s].name);
                    else snprintf(sl, sizeof(sl), "SLOT U%d", s + 1);
                    draw_btn(280 + s * 110, 214, 96, 42, sl,
                             (s == s_save_slot) ? amber : pan2, (s == s_save_slot) ? bg : white, brd, 1);
                }
                /* A-Z 0-9 _ Keyboard */
                static const char *k_chars = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_";
                for (int i = 0; i < 37; i++) {
                    int r = i / 10, c = i % 10;
                    char ch[2] = { k_chars[i], '\0' };
                    draw_btn(240 + c * 80, 274 + r * 56, 72, 48, ch, pan2, white, brd, 2);
                }
                draw_btn(800, 442, 152, 48, "BKSP", pan2, red, red, 2);
                draw_btn(240, 520, 240, 54, "CANCEL", pan2, white, brd, 2);
                draw_btn(792, 520, 240, 54, "SAVE", green, bg, white, 2);
            }
        } else {
            /* MOD & FX Page */
            p4_gfx_text(24, 82, "AMP ENVELOPE (DRAG BREAKPOINTS)", amber, bg, 2);
            p4_ui_draw_adsr(&s_ui_adsr);
            p4_gfx_text(24, 412, "MASTER STEREO OUTPUT OSCILLOSCOPE", cyan, bg, 2);
            p4_ui_draw_scope((p4_ui_rect_t){ 24, 440, 624, 250 }, s_scope_ring, 256, green);

            static const uint16_t fx_ids[6] = {
                CTRL_LFO1_RATE, CTRL_LFO1_AMT, CTRL_CHORUS, CTRL_DELAY, CTRL_REVERB, CTRL_VOLUME
            };
            static const char *fx_lbls[6] = { "LFO1 RATE", "LFO1 DEPTH", "BBD CHORUS", "TAPE DELAY", "FDN REVERB", "MASTER VOL" };
            const uint16_t fx_cols[6] = { amber, violet, cyan, amber, green, green };
            for (int i = 0; i < 6; i++) {
                draw_slider(680, 88 + i * 92, 576, 76, fx_lbls[i], p4_ctrl_get_value(fx_ids[i]),
                            fx_cols[i], bg, hdr, brd, white);
            }
        }
        if (s_toast_ticks > 0) {
            s_toast_ticks--;
            draw_btn(420, 650, 440, 44, s_toast_msg, green, bg, white, 2);
        }
        return;
    }

    /* Compact 240x240 WebUI Virtual Display */
    p4_gfx_clear(bg);
    p4_gfx_fill_rect(0, 0, 240, 24, hdr);
    p4_gfx_text(6, 8, "P4-PRISM", cyan, hdr, 1);
    p4_gfx_text(80, 8, k_patches[s_patch_idx].name, amber, hdr, 1);
    if (s_page == PAGE_WAVELAB) {
        p4_ui_wt_editor_draw(&s_ui_lab_ed, &s_ed_a);
    } else {
        s_ui_3d_a.morph = s_morph_a;
        s_ui_3d_a.warp  = s_warp_a * 2.0f - 1.0f;
        s_ui_3d_a.warp_mode = (p4_wt_warp_mode_t)s_wmode_a;
        p4_ui_wt_3d_draw(&s_ui_3d_a, &s_ed_a.bank);
    }
    p4_ui_draw_scope((p4_ui_rect_t){ 4, 178, 232, 58 }, s_scope_ring, 256, green);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-PRISM Dual-Oscillator Spectral & Wavetable Workstation ===");
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-PRISM",
        .subtitle = "DUAL WAVETABLE + WAVE LAB",
        .version = "P4-1 LAYER 1 SDK",
        .theme = P4_SPLASH_STUDIO,
        .accent_col = p4_rgb565(56, 189, 248),
        .accent2_col = p4_rgb565(167, 139, 250),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    p4_sd_init();
    p4_mpe_init(&s_mpe, PRISM_VOICES, 12.0f);
    p4_mod_init(&s_mod);
    p4_profiler_init(&s_prof, 48000, 128);

    p4_wt_editable_init(&s_ed_a, 16);
    p4_wt_editable_init(&s_ed_b, 16);
    for (int v = 0; v < PRISM_VOICES; v++) {
        p4_wt_voice_init(&s_va[v], &s_ed_a.bank, 48000.0f);
        p4_wt_voice_init(&s_vb[v], &s_ed_b.bank, 48000.0f);
    }

    p4_moog_init(&s_filt_l, 48000.0f);
    p4_moog_init(&s_filt_r, 48000.0f);
    p4_chorus_init(&s_chorus, 48000.0f);
    p4_tape_delay_init(&s_delay, 48000.0f, 1500);
    p4_fdn_reverb_init(&s_reverb, 48000.0f);
    p4_comp_init(&s_comp, 48000.0f);

    if (p4_display_width() >= 1000) {
        p4_ui_wt_3d_init(&s_ui_3d_a, (p4_ui_rect_t){ 20,  76, 420, 276 });
        s_ui_3d_a.title = "OSC A";
        p4_ui_wt_3d_init(&s_ui_3d_b, (p4_ui_rect_t){ 460, 76, 420, 276 });
        s_ui_3d_b.title = "OSC B";
        s_ui_3d_b.theme.wave_col = p4_rgb565(167, 139, 250);
        p4_ui_wt_editor_init(&s_ui_lab_ed, (p4_ui_rect_t){ 20, 122, 1240, 314 });
        p4_ui_wt_harmonics_init(&s_ui_lab_harm, (p4_ui_rect_t){ 20, 444, 1240, 202 }, 32);
        s_ui_adsr = (p4_ui_adsr_t){ .rect = { 24, 110, 624, 280 }, .a = 0.02f, .d = 0.25f, .s = 0.78f, .r = 0.32f, .active_node = -1, .line_col = p4_rgb565(56, 189, 248) };
    } else {
        p4_ui_wt_3d_init(&s_ui_3d_a, (p4_ui_rect_t){ 4, 28, 232, 144 });
        p4_ui_wt_editor_init(&s_ui_lab_ed, (p4_ui_rect_t){ 4, 28, 232, 144 });
    }

    ESP_ERROR_CHECK(p4_controls_init("P4-PRISM (Dual Wavetable)", "layer1_prism"));
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_MORPH_A,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "OSC A",  .label = "Morph A",  .def = 0.28f, .midi_cc = 1,  .midi_note = -1 },
        { .id = CTRL_WARP_A,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "OSC A",  .label = "Warp A",   .def = 0.62f, .midi_cc = 75, .midi_note = -1 },
        { .id = CTRL_MORPH_B,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "OSC B",  .label = "Morph B",  .def = 0.40f, .midi_cc = 76, .midi_note = -1 },
        { .id = CTRL_WARP_B,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "OSC B",  .label = "Warp B",   .def = 0.55f, .midi_cc = 77, .midi_note = -1 },
        { .id = CTRL_OSC_MIX,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Mix",    .label = "A/B Mix",  .def = 0.42f, .midi_cc = 70, .midi_note = -1 },
        { .id = CTRL_SUB_LVL,   .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Mix",    .label = "Sub Lvl",  .def = 0.22f, .midi_cc = 72, .midi_note = -1 },
        { .id = CTRL_CUTOFF,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Filter", .label = "Cutoff",   .def = 0.78f, .midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_RESO,      .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Filter", .label = "Reso",     .def = 0.25f, .midi_cc = 71, .midi_note = -1 },
        { .id = CTRL_LFO1_RATE, .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Mod",    .label = "LFO Rate", .def = 0.28f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LFO1_AMT,  .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "Mod",    .label = "LFO Amt",  .def = 0.30f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_CHORUS,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Chorus",   .def = 0.30f, .midi_cc = 93, .midi_note = -1 },
        { .id = CTRL_DELAY,     .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Delay",    .def = 0.28f, .midi_cc = 94, .midi_note = -1 },
        { .id = CTRL_REVERB,    .type = P4_CTRL_POT,   .widget = P4_WIDGET_KNOB,   .group = "FX",     .label = "Reverb",   .def = 0.32f, .midi_cc = 91, .midi_note = -1 },
        { .id = CTRL_VOLUME,    .type = P4_CTRL_FADER, .widget = P4_WIDGET_SLIDER, .group = "Master", .label = "Master",   .def = 0.95f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) p4_ctrl_register(&ctrls[i]);
    p4_controls_set_callback(on_ctrl, NULL);
    load_patch(0);

    p4_audio_config_t acfg = {
        .sample_rate = 48000,
        .block_frames = 128,
        .volume_pct = 90,
        .enable_speaker_pa = true,
        .enable_audio_in = false,
        .render_cb = prism_render,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    p4_audio_set_gain(1.85f);
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.forward_to_audio = false;
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    uint32_t ui_div = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(5));
        ++ui_div;
        if ((ui_div % 200u) == 0u) p4_profiler_sample_memory(&s_prof);

        /* Zero-xrun dirty-driven UI refresh:
         *  - Full-screen redraw ONLY when s_ui_dirty (touch/ctrl/page change) or toast expires
         *  - When idle on OSC/3D, update ONLY the small 280x96 scope+HUD box at 10 Hz (53 KB vs 1.84 MB!)
         *  - When idle on WAVE LAB, 0 bytes/sec PSRAM display traffic! */
        if (s_ui_dirty && (ui_div % 8u) == 0u) {
            s_ui_dirty = false;
            draw_ui();
            p4_display_present();
        } else if (s_toast_ticks > 0 && (ui_div % 10u) == 0u) {
            draw_ui();
            p4_display_present();
        } else if (s_page == PAGE_OSC && !p4_settings_is_open() && p4_display_width() >= 1000 && (ui_div % 20u) == 0u) {
            uint16_t bg = p4_rgb565(6, 10, 20);
            p4_ui_draw_scope((p4_ui_rect_t){ 600, 414, 280, 96 }, s_scope_ring, 256, p4_rgb565(52, 211, 153));
            char hud[64];
            p4_profiler_format_hud(&s_prof, hud, sizeof(hud));
            p4_gfx_text(606, 420, hud, p4_rgb565(251, 191, 36), bg, 1);
            p4_display_present();
        }
    }
}
