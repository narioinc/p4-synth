#include "nova_engine.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_display_sinks.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_granular.h"
#include "p4synth/p4_mixer.h"
#include "p4synth/p4_generative.h"
#include "p4synth/p4_automation.h"
#include "p4synth/p4_preset_morph.h"
#include "p4synth/p4_mpe.h"
#include "p4synth/p4_sf2.h"
#include "p4synth/p4_patch_io.h"
#include "p4synth/p4_profiler.h"
#include "p4synth/p4_usb_audio.h"
#include "p4synth/p4_ableton_link.h"

static const char *TAG = "nova_engine";

/* Layer 1 SDK Extended Modules integrated into P4-NOVA */
static p4_granular_t      s_gran;
static p4_mixer_t         s_mixer;
static p4_turing_t        s_turing;
static p4_automation_t    s_auto;
static p4_preset_morph_t  s_morph;
static p4_mpe_t           s_mpe;
static p4_sf2_player_t    s_sf2;
static p4_profiler_t      s_prof;
static p4_ableton_link_t  s_link;
static int                s_prof_voices = -1;
static int                s_prof_fx     = -1;
static int                s_prof_gran   = -1;
static int                s_auto_cut_lane = -1;
static int                s_auto_tim_lane = -1;
static float              s_gran_mix    = 0.0f;
static float              s_gran_pitch  = 0.5f;  /* 0.5 = 0 semitones (-12..+12) */
static bool               s_gran_freeze = false;
static float              s_sc_duck     = 0.25f;
static float              s_morph_x     = 0.0f;
static float              s_morph_y     = 0.0f;
static char               s_prof_hud[64] = "CPU  0.0% | XR 0";

static float s_brightness  = 0.90f;
static float s_master_vol  = 0.95f;
static float s_master_gain = 0.35f;
static bool  s_speaker_pa  = true;
static bool  s_loading_settings = false;
static bool  s_cfg_dirty = false;
static int64_t s_cfg_dirty_us = 0;

#define NOVA_PROJ_MAGIC   0x4E4F5641U /* "NOVA" */
#define NOVA_PROJ_VERSION 2U          /* v2: 8-Track P4-NOVA (Bank A 1-4 + Bank B 5-8) */
#define TWO_PI            6.28318530718f

#define VA_VOICES         8
#define FM_VOICES         6
#define SMP_VOICES        6
#define PLUCK_VOICES      4
#define PLUCK_BUF_LEN     512
#define CHORD_VOICES      4
#define PERC_VOICES       4

typedef enum { ENV_IDLE = 0, ENV_ATK, ENV_DEC, ENV_SUS, ENV_REL } env_st_t;

typedef struct {
    bool active;
    uint8_t note;
    float vel;
    float freq;
    float ph1, ph2, ph_sub;
    float svf_lp, svf_bp;
    float last_out;     /* 2 ms micro-crossfade voice-stealing state */
    float steal_hold;
    uint8_t steal_cnt;
    env_st_t env_st;
    float env;
    uint32_t age;
} va_voice_t;

typedef struct {
    bool active;
    uint8_t note;
    float vel;
    float freq;
    float ph[4];
    float fb_prev;
    float last_out;     /* 2 ms micro-crossfade voice-stealing state */
    float steal_hold;
    uint8_t steal_cnt;
    env_st_t env_st;
    float env;
    float mod_env;
    uint32_t age;
} fm_voice_t;

typedef struct {
    bool active;
    uint8_t note;
    float vel;
    float pos;
    float step;
    float svf_lp, svf_bp;
    env_st_t env_st;
    float env;
    uint32_t age;
} smp_voice_t;

typedef struct {
    bool active;
    uint8_t lane;
    float vel;
    float pos;
    float phase;
    float env;
    float pitch_env;
    uint32_t rng;
} drum_voice_t;

/* Schroeder Stereo Reverb in PSRAM */
#define REV_COMBS 4
#define REV_APS   2
static const uint32_t s_comb_len_l[REV_COMBS] = { 1687, 1601, 2053, 2251 };
static const uint32_t s_comb_len_r[REV_COMBS] = { 1723, 1637, 2089, 2287 };
static const uint32_t s_ap_len_l[REV_APS]     = { 347, 113 };
static const uint32_t s_ap_len_r[REV_APS]     = { 367, 127 };

typedef struct {
    float *buf;
    uint32_t len;
    uint32_t idx;
    float lp;
} rev_line_t;

/* Global Engine State */
static uint32_t s_sr = 48000;
static float    s_inv_sr = 1.0f / 48000.0f;
static uint32_t s_voice_age = 0;

static nova_project_t s_proj;
static volatile nova_page_t s_page = NOVA_PAGE_MIX;
static volatile uint8_t s_active_trk = NOVA_TRK_VA;
static volatile uint8_t s_cur_step = 0;
static volatile uint8_t s_proj_slot = 0;
static volatile bool s_playing = false;
static volatile bool s_recording = false;
static volatile bool s_arp_on = false;
static volatile int  s_last_note = -1;
static volatile float s_trk_peak[NOVA_NUM_TRACKS] = {0};

static char s_toast[32] = "P4-NOVA READY";
static int  s_toast_ticks = 40;

static va_voice_t   s_va[VA_VOICES];
static fm_voice_t   s_fm[FM_VOICES];
static smp_voice_t  s_smp[SMP_VOICES];
static drum_voice_t s_drums[NOVA_NUM_DRUMS];

/* Bank B (Tracks 5-8) Lightweight DSP Voice Pools (< 10 KB total SRAM!) */
typedef struct {
    bool     active;
    uint8_t  note;
    float    vel;
    float    freq;
    float    target_freq;
    float    ph;
    float    svf_lp, svf_bp;
    float    flt_env;
    env_st_t env_st;
    float    env;
} acid_voice_t;

typedef struct {
    bool     active;
    uint8_t  note;
    float    vel;
    uint16_t len;
    uint16_t idx;
    float    prev;
    float    damp;
    uint32_t age;
    float    buf[PLUCK_BUF_LEN];
} pluck_voice_t;

typedef struct {
    bool     active;
    uint8_t  note;
    float    vel;
    float    freq[4];
    float    ph[4];
    float    svf_lp, svf_bp;
    env_st_t env_st;
    float    env;
    uint32_t age;
} chord_voice_t;

typedef struct {
    bool     active;
    float    vel;
    float    base_f;
    float    ph_c, ph_m;
    float    env;
    float    p_env;
    uint32_t age;
} perc_voice_t;

static acid_voice_t  s_acid;
static pluck_voice_t s_pluck[PLUCK_VOICES];
static chord_voice_t s_chord[CHORD_VOICES];
static perc_voice_t  s_perc[PERC_VOICES];

/* SD Card WAV Samples & Drums in 32 MB PSRAM + Built-in Fallback Wavetable */
static p4_wav_sample_t s_sd_samples[P4_SD_MAX_SAMPLES];
static int s_num_sd_samples = 0;
static p4_wav_sample_t s_sd_drums[NOVA_NUM_DRUMS];
static int s_num_sd_drums = 0;
static p4_wav_sample_t s_builtin_wav;
static float *s_wt_bank[NOVA_NUM_VOICES] = {0}; /* 15 built-in iconic wavetables (1024 floats each in PSRAM) */

/* Sequencer & Arpeggiator State */
static float s_step_phase = 0.0f;
static uint32_t s_rng = 0x12345678u;
static uint8_t s_held_notes[8];
static int s_num_held = 0;
static int s_arp_idx = 0;
static uint8_t s_seq_note[NOVA_NUM_TRACKS] = {0};
static uint8_t s_seq_gate[NOVA_NUM_TRACKS] = {0};

static void all_notes_off(void)
{
    for (int i = 0; i < VA_VOICES; i++)    if (s_va[i].active)    s_va[i].env_st    = ENV_REL;
    for (int i = 0; i < FM_VOICES; i++)    if (s_fm[i].active)    s_fm[i].env_st    = ENV_REL;
    for (int i = 0; i < SMP_VOICES; i++)   if (s_smp[i].active)   s_smp[i].env_st   = ENV_REL;
    if (s_acid.active) s_acid.env_st = ENV_REL;
    for (int i = 0; i < PLUCK_VOICES; i++) s_pluck[i].active = false;
    for (int i = 0; i < CHORD_VOICES; i++) if (s_chord[i].active) s_chord[i].env_st = ENV_REL;
    for (int i = 0; i < PERC_VOICES; i++)  s_perc[i].active = false;
    for (int t = 0; t < NOVA_NUM_TRACKS; t++) { s_seq_note[t] = 0; s_seq_gate[t] = 0; }
}

/* Master Stereo Delay & Reverb in PSRAM */
#define DELAY_MAX_SAMPLES 96000U /* 2.0 sec @ 48 kHz */
static float *s_dly_l = NULL;
static float *s_dly_r = NULL;
static uint32_t s_dly_idx = 0;

static rev_line_t s_comb_l[REV_COMBS], s_comb_r[REV_COMBS];
static rev_line_t s_ap_l[REV_APS],     s_ap_r[REV_APS];

/* Oscilloscope capture */
static int8_t s_scope[NOVA_SCOPE_LEN];
static int s_scope_pos = 0;
static int s_scope_decim = 0;

static inline float midi_to_hz(uint8_t note)
{
    return 440.0f * powf(2.0f, ((float)note - 69.0f) * (1.0f / 12.0f));
}

static inline float fast_noise(uint32_t *st)
{
    *st = (*st * 1664525u + 1013904223u);
    return ((float)(int32_t)(*st) * (1.0f / 2147483648.0f));
}

static inline float flush_denormal(float x)
{
    return (fabsf(x) < 1e-18f || !isfinite(x)) ? 0.0f : x;
}

static inline float poly_blep(float t, float dt)
{
    if (dt <= 0.0f) return 0.0f;
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

static inline float step_adsr(env_st_t *st, float *env, const nova_track_cfg_t *tc)
{
    /* Minimum 2.5 ms attack prevents hard step clicks on note onset; exponential release avoids tail clicks */
    float atk = 0.0025f + tc->attack * tc->attack * 0.8f;
    float dec = 0.015f  + tc->decay  * tc->decay  * 1.5f;
    float sus = tc->sustain;
    float rel = 0.020f  + tc->release * tc->release * 2.0f;

    switch (*st) {
    case ENV_ATK:
        *env += s_inv_sr / atk;
        if (*env >= 1.0f) { *env = 1.0f; *st = ENV_DEC; }
        break;
    case ENV_DEC:
        *env -= (1.0f - sus) * (s_inv_sr / dec);
        if (*env <= sus) { *env = sus; *st = ENV_SUS; }
        break;
    case ENV_SUS:
        *env += 0.002f * (sus - *env);
        break;
    case ENV_REL:
        *env *= (1.0f - (5.0f * s_inv_sr / rel));
        if (*env <= 0.0004f) { *env = 0.0f; *st = ENV_IDLE; }
        break;
    default:
        *env = 0.0f;
        break;
    }
    return *env;
}

/* ============================================================================
 * Triggering Notes on Each Track
 * ============================================================================ */
static void trig_va(uint8_t note, float vel, bool on)
{
    if (on) {
        int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < VA_VOICES; i++) {
            if (!s_va[i].active) { slot = i; break; }
            if (s_va[i].note == note) { slot = i; break; }
            if (s_va[i].age < oldest) { oldest = s_va[i].age; slot = i; }
        }
        va_voice_t *v = &s_va[slot];
        bool silent = (!v->active || v->env < 0.01f);
        if (!silent) {
            /* 2 ms (96-sample) micro-crossfade out of stolen voice guarantees 0 click */
            v->steal_hold = v->last_out;
            v->steal_cnt  = 96;
        }
        v->active = true;
        v->note = note;
        v->vel = vel;
        v->freq = midi_to_hz(note);
        v->svf_lp = 0.0f;
        v->svf_bp = 0.0f;
        v->env = 0.0f;
        v->env_st = ENV_ATK;
        v->age = ++s_voice_age;
    } else {
        for (int i = 0; i < VA_VOICES; i++) {
            if (s_va[i].active && s_va[i].note == note && s_va[i].env_st != ENV_REL) {
                s_va[i].env_st = ENV_REL;
            }
        }
    }
}

static void trig_fm(uint8_t note, float vel, bool on)
{
    if (on) {
        int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < FM_VOICES; i++) {
            if (!s_fm[i].active) { slot = i; break; }
            if (s_fm[i].note == note) { slot = i; break; }
            if (s_fm[i].age < oldest) { oldest = s_fm[i].age; slot = i; }
        }
        fm_voice_t *v = &s_fm[slot];
        bool silent = (!v->active || v->env < 0.01f);
        if (!silent) {
            v->steal_hold = v->last_out;
            v->steal_cnt  = 96;
        }
        v->active = true;
        v->note = note;
        v->vel = vel;
        v->freq = midi_to_hz(note);
        v->ph[0] = v->ph[1] = v->ph[2] = v->ph[3] = 0.0f;
        v->fb_prev = 0.0f;
        v->env = 0.0f;
        v->env_st = ENV_ATK;
        v->mod_env = 1.0f;
        v->age = ++s_voice_age;
    } else {
        for (int i = 0; i < FM_VOICES; i++) {
            if (s_fm[i].active && s_fm[i].note == note && s_fm[i].env_st != ENV_REL) {
                s_fm[i].env_st = ENV_REL;
            }
        }
    }
}

static const p4_wav_sample_t *get_active_sampler_wav(void)
{
    if (s_num_sd_samples > 0) {
        int idx = s_proj.tracks[NOVA_TRK_SAMPLER].sample_idx % s_num_sd_samples;
        if (s_sd_samples[idx].loaded) return &s_sd_samples[idx];
    }
    return &s_builtin_wav;
}

static void trig_sampler(uint8_t note, float vel, bool on)
{
    const nova_track_cfg_t *tc = &s_proj.tracks[NOVA_TRK_SAMPLER];
    bool use_wt = ((tc->voice_idx & 15u) < 15u && s_wt_bank[tc->voice_idx & 15u] != NULL);
    const p4_wav_sample_t *w = get_active_sampler_wav();
    if (!use_wt && (!w || !w->pcm || w->num_frames == 0)) return;

    if (on) {
        int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < SMP_VOICES; i++) {
            if (!s_smp[i].active) { slot = i; break; }
            if (s_smp[i].note == note) { slot = i; break; }
            if (s_smp[i].age < oldest) { oldest = s_smp[i].age; slot = i; }
        }
        smp_voice_t *v = &s_smp[slot];
        bool silent = (!v->active || v->env < 0.01f);
        v->active = true;
        v->note = note;
        v->vel = vel;
        if (use_wt) {
            float hz = midi_to_hz(note);
            v->step = hz * (float)NOVA_WT_LEN * s_inv_sr;
            v->pos  = 0.0f;
        } else {
            float ratio = powf(2.0f, ((float)note - 60.0f) * (1.0f / 12.0f));
            v->step = ratio * ((float)w->sample_rate * s_inv_sr);
            v->pos = tc->shape * (float)(w->num_frames / 2u);
        }
        if (silent) {
            v->svf_lp = 0.0f;
            v->svf_bp = 0.0f;
            v->env = 0.0f;
        }
        v->env_st = ENV_ATK;
        v->age = ++s_voice_age;
    } else {
        for (int i = 0; i < SMP_VOICES; i++) {
            if (s_smp[i].active && s_smp[i].note == note && s_smp[i].env_st != ENV_REL) {
                s_smp[i].env_st = ENV_REL;
            }
        }
    }
}

static void trig_drum_lane(uint8_t lane, float vel)
{
    if (lane >= NOVA_NUM_DRUMS) return;
    drum_voice_t *d = &s_drums[lane];
    d->active = true;
    d->lane = lane;
    d->vel = vel;
    d->pos = 0.0f;
    d->phase = 0.0f;
    d->env = 1.0f;
    d->pitch_env = 1.0f;
    d->rng = 0x9E3779B9u ^ ((uint32_t)lane * 12345u) ^ (++s_voice_age);
}

static void trig_acid(uint8_t note, float vel, bool on)
{
    if (on) {
        float hz = midi_to_hz(note);
        bool legato = (s_acid.active && s_acid.env_st != ENV_IDLE && s_acid.env_st != ENV_REL);
        s_acid.active = true;
        s_acid.note = note;
        s_acid.vel = vel;
        s_acid.target_freq = hz;
        if (!legato) {
            s_acid.freq = hz;
            s_acid.env_st = ENV_ATK;
            s_acid.flt_env = 1.0f;
        } else {
            /* Acid 303 slide/accent! */
            s_acid.flt_env = fminf(1.0f, s_acid.flt_env + 0.55f);
        }
    } else if (s_acid.active && s_acid.note == note) {
        s_acid.env_st = ENV_REL;
    }
}

static void trig_pluck(uint8_t note, float vel, bool on)
{
    if (!on) return;
    int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < PLUCK_VOICES; i++) {
        if (!s_pluck[i].active) { slot = i; break; }
        if (s_pluck[i].age < oldest) { oldest = s_pluck[i].age; slot = i; }
    }
    pluck_voice_t *v = &s_pluck[slot];
    float hz = midi_to_hz(note);
    uint16_t len = (uint16_t)((float)s_sr / fmaxf(hz, 95.0f));
    if (len < 16u) len = 16u;
    if (len >= PLUCK_BUF_LEN) len = PLUCK_BUF_LEN - 1u;
    v->active = true;
    v->note = note;
    v->vel = vel;
    v->len = len;
    v->idx = 0;
    v->prev = 0.0f;
    v->damp = 0.990f + s_proj.tracks[NOVA_TRK_PLUCK].decay * 0.009f;
    v->age = ++s_voice_age;
    uint32_t r = 0x7351A2B3u ^ ((uint32_t)note * 2654435761u) ^ s_voice_age;
    float shape = s_proj.tracks[NOVA_TRK_PLUCK].shape;
    for (uint16_t k = 0; k < len; k++) {
        float n = fast_noise(&r);
        float tri = 2.0f * fabsf(2.0f * ((float)k / (float)len) - 1.0f) - 1.0f;
        v->buf[k] = (n * (0.35f + 0.65f * shape) + tri * (0.65f - 0.5f * shape)) * vel;
    }
}

static void trig_chord(uint8_t note, float vel, bool on)
{
    static const int8_t ivals[4][4] = {
        { 0, 3, 7, 10 }, /* Min7 */
        { 0, 4, 7, 11 }, /* Maj7 */
        { 0, 5, 7, 12 }, /* Sus4 */
        { 0, 3, 7, 14 }, /* Min9 */
    };
    if (on) {
        int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < CHORD_VOICES; i++) {
            if (!s_chord[i].active) { slot = i; break; }
            if (s_chord[i].note == note) { slot = i; break; }
            if (s_chord[i].age < oldest) { oldest = s_chord[i].age; slot = i; }
        }
        chord_voice_t *v = &s_chord[slot];
        bool silent = (!v->active || v->env < 0.01f);
        uint8_t ctype = s_proj.tracks[NOVA_TRK_CHORD].voice_idx & 3u;
        v->active = true;
        v->note = note;
        v->vel = vel;
        for (int n = 0; n < 4; n++) v->freq[n] = midi_to_hz((uint8_t)(note + ivals[ctype][n]));
        if (silent) { v->svf_lp = 0.0f; v->svf_bp = 0.0f; v->env = 0.0f; }
        v->env_st = ENV_ATK;
        v->age = ++s_voice_age;
    } else {
        for (int i = 0; i < CHORD_VOICES; i++) {
            if (s_chord[i].active && s_chord[i].note == note && s_chord[i].env_st != ENV_REL) {
                s_chord[i].env_st = ENV_REL;
            }
        }
    }
}

static void trig_perc(uint8_t note, float vel, bool on)
{
    if (!on) return;
    int slot = 0; uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < PERC_VOICES; i++) {
        if (!s_perc[i].active) { slot = i; break; }
        if (s_perc[i].age < oldest) { oldest = s_perc[i].age; slot = i; }
    }
    perc_voice_t *v = &s_perc[slot];
    v->active = true;
    v->vel = vel;
    v->base_f = midi_to_hz(note);
    v->ph_c = 0.0f;
    v->ph_m = 0.0f;
    v->env = 1.0f;
    v->p_env = 1.0f;
    v->age = ++s_voice_age;
}

static void trig_track(uint8_t trk, uint8_t note, float vel, bool on)
{
    if (trk == NOVA_TRK_VA) trig_va(note, vel, on);
    else if (trk == NOVA_TRK_FM) trig_fm(note, vel, on);
    else if (trk == NOVA_TRK_SAMPLER) trig_sampler(note, vel, on);
    else if (trk == NOVA_TRK_DRUMS && on) {
        /* Map MIDI notes C2.. (36..) or any octave modulo 8 to drum lanes 0..7 */
        trig_drum_lane((uint8_t)(note % NOVA_NUM_DRUMS), vel);
    } else if (trk == NOVA_TRK_ACID)  trig_acid(note, vel, on);
    else if (trk == NOVA_TRK_PLUCK) trig_pluck(note, vel, on);
    else if (trk == NOVA_TRK_CHORD) trig_chord(note, vel, on);
    else if (trk == NOVA_TRK_PERC)  trig_perc(note, vel, on);
}

/* ============================================================================
 * Factory Groove & Euclidean Generator
 * ============================================================================ */
static void load_factory_groove(void)
{
    memset(&s_proj, 0, sizeof(s_proj));
    s_proj.magic      = NOVA_PROJ_MAGIC;
    s_proj.version    = NOVA_PROJ_VERSION;
    s_proj.bpm        = 120.0f;
    s_proj.swing      = 0.12f;
    s_proj.delay_mix  = 0.28f;
    s_proj.delay_fb   = 0.42f;
    s_proj.reverb_mix = 0.25f;
    s_proj.drive      = 0.18f;

    /* Track 0: VA-POLY (Deep Synthwave / Acid Bassline) */
    nova_track_cfg_t *t0 = &s_proj.tracks[NOVA_TRK_VA];
    t0->volume = 0.78f; t0->pan = -0.10f; t0->shape = 0.65f; t0->timbre = 0.35f;
    t0->cutoff = 0.58f; t0->reso = 0.42f; t0->attack = 0.02f; t0->decay = 0.28f; t0->sustain = 0.35f; t0->release = 0.22f;
    const uint8_t bass[16] = { 36, 0, 36, 48, 0, 36, 43, 0, 39, 0, 39, 51, 0, 41, 43, 46 };
    for (int i = 0; i < 16; i++) {
        t0->steps[i].note = bass[i]; t0->steps[i].vel = (i % 4 == 0) ? 115 : 90; t0->steps[i].prob = 100; t0->steps[i].gate = 1;
    }

    /* Track 1: FM-4OP (Sparkling DX Bell / E-Piano Arp) */
    nova_track_cfg_t *t1 = &s_proj.tracks[NOVA_TRK_FM];
    t1->volume = 0.68f; t1->pan = 0.25f; t1->shape = 0.30f; t1->timbre = 0.48f;
    t1->cutoff = 0.85f; t1->reso = 0.15f; t1->attack = 0.01f; t1->decay = 0.35f; t1->sustain = 0.25f; t1->release = 0.45f;
    const uint8_t mel[16] = { 60, 0, 67, 0, 72, 0, 70, 67, 63, 0, 67, 0, 75, 0, 74, 0 };
    for (int i = 0; i < 16; i++) {
        t1->steps[i].note = mel[i]; t1->steps[i].vel = 95; t1->steps[i].prob = 100; t1->steps[i].gate = 1;
    }

    /* Track 2: SAMPLER (Lush Chord Stab / SD WAV Pad) */
    nova_track_cfg_t *t2 = &s_proj.tracks[NOVA_TRK_SAMPLER];
    t2->volume = 0.62f; t2->pan = -0.25f; t2->shape = 0.0f; t2->timbre = 0.55f;
    t2->cutoff = 0.72f; t2->reso = 0.18f; t2->attack = 0.10f; t2->decay = 0.45f; t2->sustain = 0.65f; t2->release = 0.55f;
    const uint8_t pad[16] = { 60, 0, 0, 0, 0, 0, 0, 0, 63, 0, 0, 0, 65, 0, 0, 0 };
    for (int i = 0; i < 16; i++) {
        t2->steps[i].note = pad[i]; t2->steps[i].vel = 88; t2->steps[i].prob = 100; t2->steps[i].gate = 2;
    }

    /* Track 3: DRUMS (Bitmask per step: b0=Kick, b1=Snare, b2=CH, b3=OH, b4=Clap, b5=Tom, b6=Rim, b7=Crash) */
    nova_track_cfg_t *t3 = &s_proj.tracks[NOVA_TRK_DRUMS];
    t3->volume = 0.85f; t3->pan = 0.0f; t3->shape = 0.50f; t3->timbre = 0.45f;
    t3->cutoff = 0.95f; t3->reso = 0.10f; t3->attack = 0.01f; t3->decay = 0.35f; t3->sustain = 0.0f; t3->release = 0.2f;
    const uint8_t drm[16] = {
        0x05, 0x04, 0x08, 0x04,  /* K+CH, CH, OH, CH */
        0x16, 0x04, 0x05, 0x04,  /* S+Clap+CH, CH, K+CH, CH */
        0x05, 0x04, 0x48, 0x04,  /* K+CH, CH, Rim+OH, CH */
        0x16, 0x04, 0x24, 0x09,  /* S+Clap+CH, CH, Tom+CH, K+OH */
    };
    for (int i = 0; i < 16; i++) {
        t3->steps[i].note = drm[i]; t3->steps[i].vel = 112; t3->steps[i].prob = 100; t3->steps[i].gate = 1;
    }

    /* Track 4: ACID-303 (Resonant TB-303 Squelch Sub/Acid Line — muted by default until unmuted on MIX!) */
    nova_track_cfg_t *t4 = &s_proj.tracks[NOVA_TRK_ACID];
    t4->volume = 0.62f; t4->pan = 0.0f; t4->shape = 0.85f; t4->timbre = 0.55f;
    t4->cutoff = 0.44f; t4->reso = 0.82f; t4->attack = 0.00f; t4->decay = 0.22f; t4->sustain = 0.18f; t4->release = 0.12f;
    t4->muted = 1;
    const uint8_t acid_p[16] = { 36, 0, 48, 36, 0, 39, 43, 0, 36, 48, 0, 46, 43, 0, 39, 41 };
    for (int i = 0; i < 16; i++) { t4->steps[i].note = acid_p[i]; t4->steps[i].vel = 105; t4->steps[i].prob = 100; t4->steps[i].gate = 1; }

    /* Track 5: PLUCK-KS (Karplus-Strong Plucked Arp — muted by default until unmuted on MIX!) */
    nova_track_cfg_t *t5 = &s_proj.tracks[NOVA_TRK_PLUCK];
    t5->volume = 0.64f; t5->pan = 0.30f; t5->shape = 0.55f; t5->timbre = 0.40f;
    t5->cutoff = 0.80f; t5->reso = 0.15f; t5->attack = 0.00f; t5->decay = 0.55f; t5->sustain = 0.0f; t5->release = 0.30f;
    t5->muted = 1;
    const uint8_t plk_p[16] = { 60, 0, 63, 67, 0, 72, 0, 67, 65, 0, 67, 70, 0, 72, 67, 0 };
    for (int i = 0; i < 16; i++) { t5->steps[i].note = plk_p[i]; t5->steps[i].vel = 96; t5->steps[i].prob = 100; t5->steps[i].gate = 1; }

    /* Track 6: CHORD-PAD (1-Finger Dub/House Chord Stabs — muted by default until unmuted on MIX!) */
    nova_track_cfg_t *t6 = &s_proj.tracks[NOVA_TRK_CHORD];
    t6->volume = 0.56f; t6->pan = -0.30f; t6->shape = 0.45f; t6->timbre = 0.50f;
    t6->cutoff = 0.62f; t6->reso = 0.32f; t6->attack = 0.06f; t6->decay = 0.40f; t6->sustain = 0.58f; t6->release = 0.50f;
    t6->muted = 1;
    const uint8_t chd_p[16] = { 0, 0, 48, 0, 0, 0, 0, 0, 0, 0, 51, 0, 0, 0, 53, 0 };
    for (int i = 0; i < 16; i++) { t6->steps[i].note = chd_p[i]; t6->steps[i].vel = 92; t6->steps[i].prob = 100; t6->steps[i].gate = 2; }

    /* Track 7: PERC-FM (Syncopated Metallic FM Percussion — muted by default until unmuted on MIX!) */
    nova_track_cfg_t *t7 = &s_proj.tracks[NOVA_TRK_PERC];
    t7->volume = 0.62f; t7->pan = 0.20f; t7->shape = 0.60f; t7->timbre = 0.65f;
    t7->cutoff = 0.85f; t7->reso = 0.20f; t7->attack = 0.00f; t7->decay = 0.28f; t7->sustain = 0.0f; t7->release = 0.15f;
    t7->muted = 1;
    const uint8_t prc_p[16] = { 0, 0, 55, 0, 0, 62, 0, 58, 0, 0, 55, 67, 0, 0, 62, 0 };
    for (int i = 0; i < 16; i++) { t7->steps[i].note = prc_p[i]; t7->steps[i].vel = 100; t7->steps[i].prob = 100; t7->steps[i].gate = 1; }
}

static void generate_euclidean_pattern(uint8_t trk)
{
    nova_track_cfg_t *tc = &s_proj.tracks[trk];
    if (trk == NOVA_TRK_DRUMS) {
        s_rng = s_rng * 1664525u + 1013904223u;
        uint8_t k_hits = (uint8_t)(4 + ((s_rng >> 20) % 4));
        uint8_t h_hits = (uint8_t)(7 + ((s_rng >> 12) % 6));
        uint64_t kick_m = p4_gen_euclidean(k_hits, 16, 0);
        uint64_t hat_m  = p4_gen_euclidean(h_hits, 16, 1);
        uint64_t rim_m  = p4_gen_euclidean(3, 16, 2);
        for (int i = 0; i < 16; i++) {
            uint8_t mask = 0;
            if (kick_m & (1ULL << i)) mask |= 0x01; /* Kick */
            if (i == 4 || i == 12)    mask |= 0x12; /* Snare + Clap */
            if (hat_m  & (1ULL << i)) mask |= (i % 4 == 2) ? 0x08 : 0x04;
            if (rim_m  & (1ULL << i)) mask |= 0x40; /* Rim */
            tc->steps[i].note = mask;
            tc->steps[i].vel  = 108;
        }
    } else {
        s_rng = s_rng * 1664525u + 1013904223u;
        uint8_t hits = (uint8_t)(5 + ((s_rng >> 24) % 7));
        uint64_t trig_m = p4_gen_euclidean(hits, 16, (uint8_t)((s_rng >> 8) & 3u));
        s_turing.root_note = (trk == NOVA_TRK_VA) ? 36 : 60;
        for (int i = 0; i < 16; i++) {
            if (trig_m & (1ULL << i)) {
                tc->steps[i].note = p4_turing_step(&s_turing);
                tc->steps[i].vel  = (uint8_t)(88 + (uint8_t)(p4_turing_cv(&s_turing) * 35.0f));
            } else {
                tc->steps[i].note = 0;
            }
        }
    }
    nova_engine_toast("EUCLID+TURING GEN!");
}

/* ============================================================================
 * Built-in Harmonic Chord Wavetable Fallback (in PSRAM)
 * ============================================================================ */
static void build_builtin_wavetable(void)
{
    uint32_t n = 48000u; /* 1.0 sec lush Cmin9 shimmer chord @ 48 kHz */
    float *pcm = (float *)heap_caps_malloc(n * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) return;
    const float freqs[5] = { 261.63f, 311.13f, 392.00f, 466.16f, 587.33f };
    for (uint32_t i = 0; i < n; i++) {
        float t = (float)i * (1.0f / 48000.0f);
        float s = 0.0f;
        for (int h = 0; h < 5; h++) {
            s += sinf(TWO_PI * freqs[h] * t) * 0.16f;
            s += sinf(TWO_PI * (freqs[h] * 2.003f) * t) * 0.06f;
        }
        /* Smooth loop crossfade window */
        float env = 1.0f;
        if (i < 240) env = (float)i / 240.0f;
        else if (i > n - 240) env = (float)(n - i) / 240.0f;
        pcm[i] = s * env;
    }
    snprintf(s_builtin_wav.name, sizeof(s_builtin_wav.name), "BUILTIN:CMIN9");
    s_builtin_wav.pcm = pcm;
    s_builtin_wav.num_frames = n;
    s_builtin_wav.sample_rate = 48000;
    s_builtin_wav.loaded = true;
}

/* ============================================================================
 * Public Lifecycle & SD Integration
 * ============================================================================ */
void nova_engine_init(uint32_t sample_rate)
{
    s_sr = sample_rate ? sample_rate : 48000u;
    s_inv_sr = 1.0f / (float)s_sr;

    memset(s_va, 0, sizeof(s_va));
    memset(s_fm, 0, sizeof(s_fm));
    memset(s_smp, 0, sizeof(s_smp));
    memset(s_drums, 0, sizeof(s_drums));

    /* Allocate Stereo Delay & Schroeder Reverb lines in 32 MB PSRAM */
    s_dly_l = (float *)heap_caps_calloc(DELAY_MAX_SAMPLES, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_dly_r = (float *)heap_caps_calloc(DELAY_MAX_SAMPLES, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);

    for (int i = 0; i < REV_COMBS; i++) {
        s_comb_l[i].len = s_comb_len_l[i];
        s_comb_l[i].buf = (float *)heap_caps_calloc(s_comb_l[i].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_comb_r[i].len = s_comb_len_r[i];
        s_comb_r[i].buf = (float *)heap_caps_calloc(s_comb_r[i].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    for (int i = 0; i < REV_APS; i++) {
        s_ap_l[i].len = s_ap_len_l[i];
        s_ap_l[i].buf = (float *)heap_caps_calloc(s_ap_l[i].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_ap_r[i].len = s_ap_len_r[i];
        s_ap_r[i].buf = (float *)heap_caps_calloc(s_ap_r[i].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    build_builtin_wavetable();
    for (int k = 0; k < NOVA_NUM_VOICES - 1; k++) {
        s_wt_bank[k] = (float *)heap_caps_malloc(NOVA_WT_LEN * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (s_wt_bank[k]) {
            nova_preset_synth_wavetable((uint8_t)k, s_wt_bank[k], NOVA_WT_LEN);
        }
    }
    load_factory_groove();

    /* Initialize Extended Layer 1 SDK Modules */
    p4_granular_init(&s_gran, (float)s_sr, 3.0f);
    p4_granular_params_t gp = s_gran.params;
    gp.mix = s_gran_mix;
    gp.freeze = s_gran_freeze;
    p4_granular_set_params(&s_gran, &gp);

    p4_mixer_init(&s_mixer, (float)s_sr, NOVA_NUM_TRACKS);
    p4_mixer_set_sidechain_source(&s_mixer, NOVA_TRK_DRUMS);
    for (uint8_t t = 0; t < NOVA_NUM_TRACKS; t++) {
        p4_mix_ch_params_t ch = {
            .gain = 1.0f,
            .pan = s_proj.tracks[t].pan,
            .sidechain_duck = (t == NOVA_TRK_DRUMS) ? 0.0f : s_sc_duck,
        };
        p4_mixer_set_channel(&s_mixer, t, &ch);
    }

    p4_turing_init(&s_turing, 0x5034A1B2U, 8, 48, 0x05AD); /* C natural minor */
    p4_auto_init(&s_auto);
    s_auto_cut_lane = p4_auto_add_lane(&s_auto, NOVA_CTRL_CUTOFF, NOVA_NUM_STEPS, 0.58f, true);
    s_auto_tim_lane = p4_auto_add_lane(&s_auto, NOVA_CTRL_TIMBRE, NOVA_NUM_STEPS, 0.35f, true);

    /* 4-Scene X/Y Patch Morpher (shape, timbre, cutoff, reso) */
    p4_morph_init(&s_morph, 4);
    const float sc_a[4] = { 0.65f, 0.25f, 0.42f, 0.20f }; /* TL: Warm Analog */
    const float sc_b[4] = { 0.85f, 0.72f, 0.88f, 0.68f }; /* TR: Acid Squelch */
    const float sc_c[4] = { 0.22f, 0.55f, 0.76f, 0.15f }; /* BL: Glass Bell */
    const float sc_d[4] = { 0.15f, 0.85f, 0.24f, 0.55f }; /* BR: Dark Sub Drone */
    p4_morph_capture_scene(&s_morph, 0, sc_a);
    p4_morph_capture_scene(&s_morph, 1, sc_b);
    p4_morph_capture_scene(&s_morph, 2, sc_c);
    p4_morph_capture_scene(&s_morph, 3, sc_d);

    p4_mpe_init(&s_mpe, 48.0f);
    p4_sf2_init(&s_sf2, (float)s_sr);
    p4_link_init(&s_link, s_proj.bpm, 4.0f);
    p4_uac_config_t uac_cfg = P4_UAC_CONFIG_DEFAULT();
    p4_usb_audio_init(&uac_cfg);

    p4_profiler_init(&s_prof, s_sr, 64);
    s_prof_voices = p4_profiler_register_slot(&s_prof, "VOICES");
    s_prof_fx     = p4_profiler_register_slot(&s_prof, "FX");
    s_prof_gran   = p4_profiler_register_slot(&s_prof, "GRAN");

    ESP_LOGI(TAG, "P4-NOVA 4-Track Groovebox initialized (64 Voices + Granular/Mixer/Morph/Auto/Euclid/Link/Prof)");
}

void nova_engine_load_sd_assets(void)
{
    s_num_sd_samples = p4_sd_scan_wav_dir(P4_SD_MOUNT_POINT "/samples", s_sd_samples, P4_SD_MAX_SAMPLES, 1024 * 1024);
    s_num_sd_drums   = p4_sd_scan_wav_dir(P4_SD_MOUNT_POINT "/drums",   s_sd_drums,   NOVA_NUM_DRUMS,    256 * 1024);
    /* Optional SoundFont 2 auto-load into PSRAM if present on SD card */
    if (p4_sf2_load_file(&s_sf2, P4_SD_MOUNT_POINT "/sf2/default.sf2", 6 * 1024 * 1024) == ESP_OK) {
        ESP_LOGI(TAG, "Loaded SoundFont /sdcard/sf2/default.sf2 (%u zones)", (unsigned)s_sf2.num_zones);
    }
    ESP_LOGI(TAG, "SD assets loaded: %d melodic WAVs, %d drum WAVs", s_num_sd_samples, s_num_sd_drums);
}

void nova_engine_toast(const char *msg)
{
    if (!msg) return;
    snprintf(s_toast, sizeof(s_toast), "%.31s", msg);
    s_toast_ticks = 30;
}

nova_page_t nova_engine_get_page(void) { return s_page; }
uint8_t nova_engine_get_active_track(void) { return s_active_trk; }

void nova_engine_select_track(uint8_t track)
{
    if (track >= NOVA_NUM_TRACKS) return;
    if (s_active_trk != track) {
        s_active_trk = track;
        const nova_track_cfg_t *tc = &s_proj.tracks[s_active_trk];
        p4_ctrl_set_value(NOVA_CTRL_TRK_VOL, tc->volume, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_SHAPE,   tc->shape,  P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_TIMBRE,  tc->timbre, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_CUTOFF,  tc->cutoff, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_RESO,    tc->reso,   P4_CTRL_SRC_HARDWARE);
        static const char *tn[NOVA_NUM_TRACKS] = {
            "TRK 1: VA-POLY",  "TRK 2: FM-4OP",    "TRK 3: SAMPLER", "TRK 4: DRUMS",
            "TRK 5: ACID-303", "TRK 6: PLUCK-KS",  "TRK 7: CHORD-PD","TRK 8: PERC-FM"
        };
        nova_engine_toast(tn[s_active_trk]);
        nova_engine_sync_leds();
    }
}

void nova_engine_select_voice(uint8_t track, uint8_t voice_idx)
{
    if (track >= NOVA_NUM_TRACKS) return;
    uint8_t v = voice_idx & 15u;
    nova_track_cfg_t *tc = &s_proj.tracks[track];
    tc->voice_idx = v;

    if (track == NOVA_TRK_VA) {
        const nova_va_preset_t *p = &g_nova_va_presets[v];
        tc->shape = p->shape; tc->timbre = p->timbre; tc->cutoff = p->cutoff; tc->reso = p->reso;
        tc->attack = p->attack; tc->decay = p->decay; tc->sustain = p->sustain; tc->release = p->release;
    } else if (track == NOVA_TRK_FM) {
        const nova_fm_preset_t *p = &g_nova_fm_presets[v];
        tc->shape = p->shape; tc->timbre = p->timbre; tc->cutoff = p->cutoff; tc->reso = p->reso;
        tc->attack = p->attack; tc->decay = p->decay; tc->sustain = p->sustain; tc->release = p->release;
    } else if (track == NOVA_TRK_SAMPLER) {
        const nova_wt_preset_t *p = &g_nova_wt_presets[v];
        tc->shape = p->shape; tc->timbre = p->timbre; tc->cutoff = p->cutoff; tc->reso = p->reso;
        tc->attack = p->attack; tc->decay = p->decay; tc->sustain = p->sustain; tc->release = p->release;
    }

    if (track == s_active_trk) {
        p4_ctrl_set_value(NOVA_CTRL_SHAPE,   tc->shape,   P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_TIMBRE,  tc->timbre,  P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_CUTOFF,  tc->cutoff,  P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_RESO,    tc->reso,    P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_ATTACK,  tc->attack,  P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_DECAY,   tc->decay,   P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_SUSTAIN, tc->sustain, P4_CTRL_SRC_INTERNAL);
        p4_ctrl_set_value(NOVA_CTRL_RELEASE, tc->release, P4_CTRL_SRC_INTERNAL);
    }
    char msg[32];
    snprintf(msg, sizeof(msg), "%02u %s", (unsigned)v + 1u, nova_preset_get_name(track, v));
    nova_engine_toast(msg);
}

void nova_engine_step_voice(uint8_t track, int delta)
{
    if (track >= NOVA_NUM_TRACKS) return;
    int next = ((int)s_proj.tracks[track].voice_idx + delta) % NOVA_NUM_VOICES;
    if (next < 0) next += NOVA_NUM_VOICES;
    nova_engine_select_voice(track, (uint8_t)next);
}

void nova_engine_toggle_track_mute(uint8_t track)
{
    if (track >= NOVA_NUM_TRACKS) return;
    s_active_trk = track;
    nova_track_cfg_t *tc = &s_proj.tracks[track];
    tc->muted = !tc->muted;
    if (tc->muted && s_seq_note[track]) {
        trig_track(track, s_seq_note[track], 0.0f, false);
        s_seq_note[track] = 0;
        s_seq_gate[track] = 0;
    }
    nova_engine_toast(tc->muted ? "TRACK MUTED" : "TRACK LIVE");
    nova_engine_sync_leds();
}

void nova_engine_toggle_step(uint8_t track, uint8_t step)
{
    if (track >= NOVA_NUM_TRACKS || step >= NOVA_NUM_STEPS) return;
    s_active_trk = track;
    nova_step_t *st = &s_proj.tracks[track].steps[step];
    if (st->note != 0) {
        st->note = 0;
    } else {
        static const uint8_t def_notes[NOVA_NUM_TRACKS] = { 48, 60, 60, 0x05, 36, 60, 48, 60 };
        st->note = def_notes[track];
        st->vel  = 110;
        st->prob = 100;
        st->gate = 2;
    }
    char b[28];
    snprintf(b, sizeof(b), "T%u S%02u %s", (unsigned)track + 1, (unsigned)step + 1, st->note ? "ON" : "OFF");
    nova_engine_toast(b);
}

void nova_engine_select_slot(uint8_t slot)
{
    if (slot >= 8) return;
    s_proj_slot = slot;
    char b[24];
    snprintf(b, sizeof(b), "SD SLOT %d", (int)s_proj_slot + 1);
    nova_engine_toast(b);
}

static void mark_settings_dirty(void)
{
    if (s_loading_settings) return;
    s_cfg_dirty = true;
    s_cfg_dirty_us = esp_timer_get_time();
}

static bool save_settings_nvs(bool show_toast)
{
    s_cfg_dirty = false;
    nvs_handle_t h = 0;
    if (nvs_open("nova_cfg", NVS_READWRITE, &h) == ESP_OK) {
        uint8_t bright_pct = (uint8_t)(s_brightness * 100.0f + 0.5f);
        uint8_t vol_pct    = (uint8_t)(s_master_vol * 100.0f + 0.5f);
        uint8_t gain_pct   = (uint8_t)(s_master_gain * 100.0f + 0.5f);
        uint8_t swing_pct  = (uint8_t)((s_proj.swing * 2.0f) * 100.0f + 0.5f);
        uint16_t bpm_int   = (uint16_t)(s_proj.bpm + 0.5f);
        nvs_set_u8(h, "bright", bright_pct);
        nvs_set_u8(h, "vol",    vol_pct);
        nvs_set_u8(h, "gain",   gain_pct);
        nvs_set_u8(h, "swing",  swing_pct);
        nvs_set_u16(h, "bpm",   bpm_int);
        nvs_set_u8(h, "spk_pa", s_speaker_pa ? 1u : 0u);
        nvs_commit(h);
        nvs_close(h);
        ESP_LOGI(TAG, "Saved global settings to NVS (bright=%u%% vol=%u%% gain=%u%% swing=%u%% bpm=%u spk=%u)",
                 bright_pct, vol_pct, gain_pct, swing_pct, (unsigned)bpm_int, (unsigned)s_speaker_pa);
        if (show_toast) nova_engine_toast("SETTINGS SAVED!");
        return true;
    }
    if (show_toast) nova_engine_toast("NVS SAVE FAILED");
    return false;
}

void nova_engine_save_settings(void)
{
    save_settings_nvs(true);
}

void nova_engine_load_settings(void)
{
    esp_err_t nvs_err = nvs_flash_init();
    if (nvs_err == ESP_ERR_NVS_NO_FREE_PAGES || nvs_err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }
    nvs_handle_t h = 0;
    if (nvs_open("nova_cfg", NVS_READONLY, &h) == ESP_OK) {
        uint8_t v = 0;
        uint16_t v16 = 0;
        if (nvs_get_u8(h, "bright", &v) == ESP_OK) {
            if (v < 5) v = 5;
            if (v > 100) v = 100;
            s_brightness = (float)v / 100.0f;
        }
        if (nvs_get_u8(h, "vol", &v) == ESP_OK) {
            if (v > 100) v = 100;
            s_master_vol = (float)v / 100.0f;
        }
        if (nvs_get_u8(h, "gain", &v) == ESP_OK) {
            if (v > 100) v = 100;
            s_master_gain = (float)v / 100.0f;
        }
        if (nvs_get_u8(h, "swing", &v) == ESP_OK) {
            if (v > 100) v = 100;
            s_proj.swing = ((float)v / 100.0f) * 0.5f;
        }
        if (nvs_get_u16(h, "bpm", &v16) == ESP_OK) {
            if (v16 >= 60 && v16 <= 200) s_proj.bpm = (float)v16;
        }
        if (nvs_get_u8(h, "spk_pa", &v) == ESP_OK) {
            s_speaker_pa = (v != 0);
        }
        nvs_close(h);
        ESP_LOGI(TAG, "Restored global settings from NVS (bright=%u%% vol=%u%% gain=%u%% swing=%u%% bpm=%.0f spk=%u)",
                 (unsigned)(s_brightness * 100.0f + 0.5f),
                 (unsigned)(s_master_vol * 100.0f + 0.5f),
                 (unsigned)(s_master_gain * 100.0f + 0.5f),
                 (unsigned)(s_proj.swing * 200.0f + 0.5f),
                 s_proj.bpm, (unsigned)s_speaker_pa);
    }
    /* Apply to hardware FIRST, then sync controls with s_loading_settings=true so
     * SPK_PA isn't toggled and auto-save isn't re-triggered on boot! */
    p4_display_set_backlight((uint8_t)(s_brightness * 100.0f + 0.5f));
    p4_audio_set_volume((uint8_t)(s_master_vol * 100.0f + 0.5f));
    p4_audio_set_gain(1.0f + s_master_gain * 4.0f);
    p4_audio_set_speaker_pa(s_speaker_pa);

    s_loading_settings = true;
    p4_ctrl_set_value(NOVA_CTRL_BRIGHT, s_brightness,              P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(NOVA_CTRL_VOLUME, s_master_vol,              P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(NOVA_CTRL_GAIN,   s_master_gain,             P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(NOVA_CTRL_SWING,  s_proj.swing * 2.0f,       P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(NOVA_CTRL_BPM,    (s_proj.bpm - 60.0f) / 140.0f, P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(NOVA_CTRL_SPK_PA, s_speaker_pa ? 1.0f : 0.0f, P4_CTRL_SRC_INTERNAL);
    s_loading_settings = false;
    s_cfg_dirty = false;
    nova_engine_sync_leds();
}

void nova_engine_sync_leds(void)
{
    p4_ctrl_set_led(NOVA_CTRL_PLAY, s_playing ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_REC,  s_recording ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_ARP,  s_arp_on ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_TAPE, p4_sd_tape_is_recording() ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_MUTE, s_proj.tracks[s_active_trk].muted ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_SPK_PA, s_speaker_pa ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_GRAN_FRZ, s_gran_freeze ? 255 : 0);
    p4_ctrl_set_led(NOVA_CTRL_LINK_SYNC, s_link.enabled ? 255 : 0);

    for (int p = 0; p < NOVA_NUM_PAGES; p++) {
        p4_ctrl_set_led((uint16_t)(NOVA_CTRL_PG_MIX + p), (s_page == (nova_page_t)p) ? 255 : 0);
    }
}

void nova_engine_handle_ctrl(uint16_t id, float value)
{
    nova_track_cfg_t *tc = &s_proj.tracks[s_active_trk];
    bool pressed = (value > 0.5f);

    switch (id) {
    case NOVA_CTRL_PLAY:
        if (pressed) {
            s_playing = !s_playing;
            if (s_playing) {
                s_cur_step = 0;
            } else {
                all_notes_off();
            }
            nova_engine_toast(s_playing ? "PLAY" : "STOP");
        }
        break;
    case NOVA_CTRL_REC:
        if (pressed) {
            s_recording = !s_recording;
            s_auto.record_armed = s_recording;
            nova_engine_toast(s_recording ? "SEQ+PLOCK REC ON" : "SEQ REC OFF");
        }
        break;
    case NOVA_CTRL_ARP:
        if (pressed) { s_arp_on = !s_arp_on; nova_engine_toast(s_arp_on ? "ARP ON" : "ARP OFF"); }
        break;
    case NOVA_CTRL_TAPE:
        if (pressed) {
            if (p4_sd_tape_is_recording()) {
                p4_sd_tape_stop();
                nova_engine_toast("TAPE SAVED!");
            } else if (p4_sd_tape_start(s_sr) == ESP_OK) {
                nova_engine_toast("TAPE REC -> SD");
            } else {
                nova_engine_toast("NO SD CARD!");
            }
        }
        break;
    case NOVA_CTRL_GEN:
        if (pressed) generate_euclidean_pattern(s_active_trk);
        break;
    case NOVA_CTRL_MUTE:
        if (pressed) {
            tc->muted = !tc->muted;
            if (tc->muted && s_seq_note[s_active_trk]) {
                trig_track(s_active_trk, s_seq_note[s_active_trk], 0.0f, false);
                s_seq_note[s_active_trk] = 0;
                s_seq_gate[s_active_trk] = 0;
            }
            nova_engine_toast(tc->muted ? "TRACK MUTED" : "TRACK LIVE");
        }
        break;

    case NOVA_CTRL_PG_MIX:   if (pressed) s_page = NOVA_PAGE_MIX;   break;
    case NOVA_CTRL_PG_SEQ:   if (pressed) s_page = NOVA_PAGE_SEQ;   break;
    case NOVA_CTRL_PG_SYNTH: if (pressed) s_page = NOVA_PAGE_SYNTH; break;
    case NOVA_CTRL_PG_FX:    if (pressed) s_page = NOVA_PAGE_FX;    break;
    case NOVA_CTRL_PG_SD:    if (pressed) s_page = NOVA_PAGE_SD;    break;
    case NOVA_CTRL_PG_SET:   if (pressed) s_page = NOVA_PAGE_SET;   break;

    case NOVA_CTRL_TRK_ENC: {
        int d = (int)value;
        int next = ((int)s_active_trk + d) % NOVA_NUM_TRACKS;
        if (next < 0) next += NOVA_NUM_TRACKS;
        s_active_trk = (uint8_t)next;
        static const char *tn[NOVA_NUM_TRACKS] = {
            "TRK 1: VA-POLY",  "TRK 2: FM-4OP",    "TRK 3: SAMPLER", "TRK 4: DRUMS",
            "TRK 5: ACID-303", "TRK 6: PLUCK-KS",  "TRK 7: CHORD-PD","TRK 8: PERC-FM"
        };
        nova_engine_toast(tn[s_active_trk]);
        break;
    }
    case NOVA_CTRL_SMP_ENC: {
        int d = (int)value;
        if (d != 0) nova_engine_step_voice(s_active_trk, d > 0 ? 1 : -1);
        break;
    }
    case NOVA_CTRL_VOICE_PREV:
        if (pressed) nova_engine_step_voice(s_active_trk, -1);
        break;
    case NOVA_CTRL_VOICE_NEXT:
        if (pressed) nova_engine_step_voice(s_active_trk, 1);
        break;
    case NOVA_CTRL_SLOT_ENC: {
        int d = (int)value;
        int n = ((int)s_proj_slot + d) % 8;
        if (n < 0) n += 8;
        s_proj_slot = (uint8_t)n;
        char b[24]; snprintf(b, sizeof(b), "SD SLOT %d", (int)s_proj_slot + 1);
        nova_engine_toast(b);
        break;
    }
    case NOVA_CTRL_SD_SAVE:
        if (pressed) {
            char rel[32]; snprintf(rel, sizeof(rel), "projects/slot_%d.p4p", (int)s_proj_slot + 1);
            if (p4_sd_save_blob(rel, &s_proj, sizeof(s_proj)) == ESP_OK) {
                /* Also export portable JSON .p4proj via Layer 1 p4_patch_io (static -> zero stack bloat!) */
                static p4_patch_doc_t pdoc;
                char jname[24], jpath[64];
                snprintf(jname, sizeof(jname), "NOVA_SLOT_%d", (int)s_proj_slot + 1);
                snprintf(jpath, sizeof(jpath), P4_SD_MOUNT_POINT "/projects/slot_%d.p4proj", (int)s_proj_slot + 1);
                p4_patch_doc_init(&pdoc, jname, "p4-nova");
                pdoc.bpm = s_proj.bpm; pdoc.swing = s_proj.swing;
                p4_patch_doc_set(&pdoc, "delay_mix", s_proj.delay_mix);
                p4_patch_doc_set(&pdoc, "reverb_mix", s_proj.reverb_mix);
                p4_patch_doc_set(&pdoc, "gran_mix", s_gran_mix);
                p4_patch_doc_set(&pdoc, "sc_duck", s_sc_duck);
                p4_patch_save_file(&pdoc, jpath);
                char b[28]; snprintf(b, sizeof(b), "SAVED SLOT %d!", (int)s_proj_slot + 1);
                nova_engine_toast(b);
            } else {
                nova_engine_toast("SD SAVE FAILED");
            }
        }
        break;
    case NOVA_CTRL_SD_LOAD:
        if (pressed) {
            char rel[32]; snprintf(rel, sizeof(rel), "projects/slot_%d.p4p", (int)s_proj_slot + 1);
            static nova_project_t tmp; size_t got = 0;
            if (p4_sd_load_blob(rel, &tmp, sizeof(tmp), &got) == ESP_OK &&
                got == sizeof(tmp) && tmp.magic == NOVA_PROJ_MAGIC) {
                if (!isfinite(tmp.bpm) || tmp.bpm < 40.0f || tmp.bpm > 240.0f) tmp.bpm = 120.0f;
                s_proj = tmp;
                char b[28]; snprintf(b, sizeof(b), "LOADED SLOT %d!", (int)s_proj_slot + 1);
                nova_engine_toast(b);
            } else {
                nova_engine_toast("SLOT EMPTY/NO SD");
            }
        }
        break;

    case NOVA_CTRL_SHAPE:   tc->shape   = value; break;
    case NOVA_CTRL_TIMBRE:
        tc->timbre = value;
        p4_auto_record_live(&s_auto, NOVA_CTRL_TIMBRE, s_cur_step, value);
        break;
    case NOVA_CTRL_CUTOFF:
        tc->cutoff = value;
        p4_auto_record_live(&s_auto, NOVA_CTRL_CUTOFF, s_cur_step, value);
        break;
    case NOVA_CTRL_RESO:    tc->reso    = value; break;
    case NOVA_CTRL_ATTACK:  tc->attack  = value; break;
    case NOVA_CTRL_DECAY:   tc->decay   = value; break;
    case NOVA_CTRL_SUSTAIN: tc->sustain = value; break;
    case NOVA_CTRL_RELEASE: tc->release = value; break;
    case NOVA_CTRL_TRK_VOL: tc->volume  = value; break;
    case NOVA_CTRL_BPM:     s_proj.bpm  = 60.0f + value * 140.0f; mark_settings_dirty(); break;
    case NOVA_CTRL_SWING:   s_proj.swing = value * 0.5f; mark_settings_dirty(); break;
    case NOVA_CTRL_DLY_MIX: s_proj.delay_mix = value; break;
    case NOVA_CTRL_DLY_FB:  s_proj.delay_fb  = value * 0.85f; break;
    case NOVA_CTRL_REV_MIX: s_proj.reverb_mix = value; break;
    case NOVA_CTRL_DRIVE:   s_proj.drive = value; break;
    case NOVA_CTRL_GAIN:
        s_master_gain = value;
        p4_audio_set_gain(1.0f + value * 4.0f);
        mark_settings_dirty();
        break;
    case NOVA_CTRL_VOLUME:
        s_master_vol = value;
        p4_audio_set_volume((uint8_t)(value * 100.0f + 0.5f));
        mark_settings_dirty();
        break;
    case NOVA_CTRL_BRIGHT: {
        float b = value < 0.05f ? 0.05f : (value > 1.0f ? 1.0f : value);
        s_brightness = b;
        p4_display_set_backlight((uint8_t)(b * 100.0f + 0.5f));
        mark_settings_dirty();
        break;
    }
    case NOVA_CTRL_SPK_PA:
        if (pressed && !s_loading_settings) {
            s_speaker_pa = !s_speaker_pa;
            p4_audio_set_speaker_pa(s_speaker_pa);
            mark_settings_dirty();
            nova_engine_toast(s_speaker_pa ? "SPEAKER PA: ON" : "SPEAKER PA: OFF");
        }
        break;
    case NOVA_CTRL_PANIC:
        if (pressed) {
            all_notes_off();
            nova_engine_toast("ALL NOTES OFF!");
        }
        break;
    case NOVA_CTRL_SAVE_CFG:
        if (pressed) nova_engine_save_settings();
        break;
    case NOVA_CTRL_GRAN_MIX: {
        s_gran_mix = value;
        p4_granular_params_t gp = s_gran.params;
        gp.mix = s_gran_mix;
        p4_granular_set_params(&s_gran, &gp);
        break;
    }
    case NOVA_CTRL_GRAN_FRZ:
        if (pressed) {
            s_gran_freeze = !s_gran_freeze;
            p4_granular_params_t gp = s_gran.params;
            gp.freeze = s_gran_freeze;
            if (s_gran_freeze && s_gran_mix < 0.25f) {
                s_gran_mix = 0.55f;
                gp.mix = s_gran_mix;
                p4_ctrl_set_value(NOVA_CTRL_GRAN_MIX, s_gran_mix, P4_CTRL_SRC_INTERNAL);
            }
            p4_granular_set_params(&s_gran, &gp);
            nova_engine_toast(s_gran_freeze ? "GRANULAR FREEZE!" : "GRANULAR LIVE");
        }
        break;
    case NOVA_CTRL_GRAN_PIT: {
        s_gran_pitch = value;
        p4_granular_params_t gp = s_gran.params;
        gp.pitch_semitones = (value - 0.5f) * 24.0f;
        p4_granular_set_params(&s_gran, &gp);
        break;
    }
    case NOVA_CTRL_SC_DUCK:
        s_sc_duck = value;
        for (uint8_t t = 0; t < NOVA_NUM_TRACKS; t++) {
            p4_mix_ch_params_t ch = s_mixer.ch[t].params;
            ch.sidechain_duck = (t == NOVA_TRK_DRUMS) ? 0.0f : s_sc_duck;
            p4_mixer_set_channel(&s_mixer, t, &ch);
        }
        break;
    case NOVA_CTRL_MORPH_X:
    case NOVA_CTRL_MORPH_Y: {
        if (id == NOVA_CTRL_MORPH_X) s_morph_x = value;
        else                         s_morph_y = value;
        float mp[4];
        p4_morph_eval_xy(&s_morph, s_morph_x, s_morph_y, mp);
        tc->shape = mp[0]; tc->timbre = mp[1]; tc->cutoff = mp[2]; tc->reso = mp[3];
        break;
    }
    case NOVA_CTRL_LINK_SYNC:
        if (pressed) {
            p4_link_set_enabled(&s_link, !s_link.enabled);
            nova_engine_toast(s_link.enabled ? "ABLETON LINK: ON" : "ABLETON LINK: OFF");
        }
        break;
    default: break;
    }
    nova_engine_sync_leds();
}

void nova_engine_note_event(bool note_on, uint8_t note, float velocity)
{
    p4_event_t ev = {
        .type = note_on ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
        .channel = 0,
        .id = note,
        .value = velocity,
        .sample_offset = 0,
    };
    p4_audio_post_event(&ev);
}

void nova_engine_get_snapshot(nova_ui_snapshot_t *out)
{
    if (!out) return;
    /* Debounced NVS auto-save: commits global settings 1.5 s after last slider/toggle edit */
    if (s_cfg_dirty && (esp_timer_get_time() - s_cfg_dirty_us) >= 1500000LL) {
        save_settings_nvs(false);
    }
    out->page = s_page;
    out->active_track = s_active_trk;
    out->cur_step = s_cur_step;
    out->project_slot = s_proj_slot;
    out->playing = s_playing;
    out->recording = s_recording;
    out->arp_on = s_arp_on;
    out->bpm = s_proj.bpm;
    out->swing = s_proj.swing;
    out->delay_mix = s_proj.delay_mix;
    out->delay_fb = s_proj.delay_fb;
    out->reverb_mix = s_proj.reverb_mix;
    out->drive = s_proj.drive;
    out->brightness = s_brightness;
    out->master_vol = s_master_vol;
    out->master_gain = s_master_gain;
    out->speaker_pa = s_speaker_pa;
    out->gran_mix = s_gran_mix;
    out->gran_pitch = s_gran_pitch;
    out->gran_freeze = s_gran_freeze;
    out->sc_duck = s_sc_duck;
    out->morph_x = s_morph_x;
    out->morph_y = s_morph_y;
    out->link_enabled = s_link.enabled;
    p4_link_set_bpm(&s_link, s_proj.bpm);
    p4_link_set_playing(&s_link, s_playing);
    p4_link_tick(&s_link, (uint64_t)esp_timer_get_time());
    p4_profiler_sample_memory(&s_prof);
    p4_profiler_format_hud(&s_prof, s_prof_hud, sizeof(s_prof_hud));
    snprintf(out->prof_hud, sizeof(out->prof_hud), "%s", s_prof_hud);
    out->last_note = s_last_note;
    out->num_sd_samples = s_num_sd_samples;
    out->num_sd_drums = s_num_sd_drums;
    const p4_wav_sample_t *w = get_active_sampler_wav();
    snprintf(out->active_sample_name, sizeof(out->active_sample_name), "%s", w ? w->name : "NONE");
    snprintf(out->toast, sizeof(out->toast), "%s", s_toast);
    out->toast_ticks = s_toast_ticks;
    if (s_toast_ticks > 0) s_toast_ticks--;
    for (int i = 0; i < NOVA_NUM_TRACKS; i++) {
        out->trk_peak[i] = s_trk_peak[i];
        s_trk_peak[i] *= 0.80f;
        out->tracks[i] = s_proj.tracks[i];
    }
    memcpy(out->scope, s_scope, sizeof(s_scope));
}

/* ============================================================================
 * Core 1 Hard Real-Time Audio Render (48 kHz, 64 frames = 1.33 ms)
 * ============================================================================ */
static void advance_sequencer_step(void)
{
    uint8_t step = s_cur_step;
    for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
        /* Release previous sequenced note when its gate expires */
        if (s_seq_gate[t] > 0) {
            s_seq_gate[t]--;
            if (s_seq_gate[t] == 0 && s_seq_note[t] != 0) {
                trig_track((uint8_t)t, s_seq_note[t], 0.0f, false);
                s_seq_note[t] = 0;
            }
        }

        const nova_track_cfg_t *tc = &s_proj.tracks[t];
        if (tc->muted) continue;
        const nova_step_t *st = &tc->steps[step];
        if (st->note == 0) continue;
        float vel = (float)st->vel * (1.0f / 127.0f);
        if (t == NOVA_TRK_DRUMS) {
            for (int lane = 0; lane < NOVA_NUM_DRUMS; lane++) {
                if (st->note & (1u << lane)) trig_drum_lane((uint8_t)lane, vel);
            }
        } else {
            if (s_seq_note[t] != 0) {
                trig_track((uint8_t)t, s_seq_note[t], 0.0f, false);
            }
            trig_track((uint8_t)t, st->note, vel, true);
            s_seq_note[t] = st->note;
            s_seq_gate[t] = st->gate ? st->gate : 1u;
        }
    }

    /* Arpeggiator on held keys */
    if (s_arp_on && s_num_held > 0) {
        uint8_t n = s_held_notes[s_arp_idx % s_num_held];
        s_arp_idx = (s_arp_idx + 1) % s_num_held;
        trig_track(s_active_trk, n, 0.85f, true);
    }

    /* Evaluate Elektron-style p-lock automation lanes on active track */
    if (s_auto_cut_lane >= 0 && s_auto.lanes[s_auto_cut_lane].lock_mask != 0ULL) {
        s_proj.tracks[s_active_trk].cutoff = p4_auto_eval(&s_auto, s_auto_cut_lane, step, 0.0f);
    }
    if (s_auto_tim_lane >= 0 && s_auto.lanes[s_auto_tim_lane].lock_mask != 0ULL) {
        s_proj.tracks[s_active_trk].timbre = p4_auto_eval(&s_auto, s_auto_tim_lane, step, 0.0f);
    }

    s_cur_step = (uint8_t)((step + 1u) & 15u);
}

static void handle_midi_event_rt(const p4_event_t *ev)
{
    if (ev->type == P4_EVT_NOTE_ON && ev->value > 0.0f) {
        uint8_t note = (uint8_t)ev->id;
        s_last_note = note;
        bool dup = false;
        for (int h = 0; h < s_num_held; h++) if (s_held_notes[h] == note) { dup = true; break; }
        if (!dup && s_num_held < 8) s_held_notes[s_num_held++] = note;
        if (s_recording) {
            nova_track_cfg_t *tc = &s_proj.tracks[s_active_trk];
            if (s_active_trk == NOVA_TRK_DRUMS) {
                tc->steps[s_cur_step].note |= (uint8_t)(1u << (note % NOVA_NUM_DRUMS));
            } else {
                tc->steps[s_cur_step].note = note;
            }
            tc->steps[s_cur_step].vel = (uint8_t)(ev->value * 127.0f);
        }
        if (!s_arp_on) trig_track(s_active_trk, note, ev->value, true);
    } else if (ev->type == P4_EVT_NOTE_OFF || (ev->type == P4_EVT_NOTE_ON && ev->value <= 0.0f)) {
        uint8_t note = (uint8_t)ev->id;
        for (int h = 0; h < s_num_held; h++) {
            if (s_held_notes[h] == note) {
                s_held_notes[h] = s_held_notes[--s_num_held];
                break;
            }
        }
        trig_track(s_active_trk, note, 0.0f, false);
    }
}

void nova_engine_render(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx)
{
    (void)user_ctx;
    size_t evt_idx = 0;

    /* 2. Sequencer 16th-note clock (with Swing applied to even/odd steps) */
    float bpm = s_proj.bpm;
    if (!isfinite(bpm) || bpm < 40.0f) bpm = 40.0f;
    if (bpm > 240.0f) bpm = 240.0f;
    float steps_per_sec = (bpm / 60.0f) * 4.0f;
    float base_step_inc = steps_per_sec * s_inv_sr;
    float swing = s_proj.swing;
    if (swing < 0.0f) swing = 0.0f;
    if (swing > 0.45f) swing = 0.45f;

    const nova_track_cfg_t *t_va   = &s_proj.tracks[NOVA_TRK_VA];
    const nova_track_cfg_t *t_fm   = &s_proj.tracks[NOVA_TRK_FM];
    const nova_track_cfg_t *t_smp  = &s_proj.tracks[NOVA_TRK_SAMPLER];
    const nova_track_cfg_t *t_drm  = &s_proj.tracks[NOVA_TRK_DRUMS];
    const nova_track_cfg_t *t_acid = &s_proj.tracks[NOVA_TRK_ACID];
    const nova_track_cfg_t *t_plk  = &s_proj.tracks[NOVA_TRK_PLUCK];
    const nova_track_cfg_t *t_chd  = &s_proj.tracks[NOVA_TRK_CHORD];
    const nova_track_cfg_t *t_prc  = &s_proj.tracks[NOVA_TRK_PERC];
    const p4_wav_sample_t *smp_wav = get_active_sampler_wav();

    /* Clamp Chamberlin SVF frequency coefficient <= 0.85 so it is unconditionally stable at all Cutoff/Reso settings */
    float va_cut = 100.0f * powf(70.0f, t_va->cutoff);
    float va_f   = 2.0f * sinf(3.14159265f * fminf(va_cut * s_inv_sr, 0.14f));
    float va_q   = 1.0f - t_va->reso * 0.82f;

    float smp_cut = 120.0f * powf(60.0f, t_smp->cutoff);
    float smp_f   = 2.0f * sinf(3.14159265f * fminf(smp_cut * s_inv_sr, 0.14f));
    float smp_q   = 1.0f - t_smp->reso * 0.78f;

    float chd_cut = 110.0f * powf(65.0f, t_chd->cutoff);
    float chd_f   = 2.0f * sinf(3.14159265f * fminf(chd_cut * s_inv_sr, 0.14f));
    float chd_q   = 1.0f - t_chd->reso * 0.80f;

    uint32_t dly_samples = (uint32_t)((float)s_sr * (60.0f / bpm) * 0.75f); /* Dotted 8th ping-pong */
    if (dly_samples < 64u) dly_samples = 64u;
    if (dly_samples >= DELAY_MAX_SAMPLES) dly_samples = DELAY_MAX_SAMPLES - 1u;

    float pk0 = 0.0f, pk1 = 0.0f, pk2 = 0.0f, pk3 = 0.0f;
    float pk4 = 0.0f, pk5 = 0.0f, pk6 = 0.0f, pk7 = 0.0f;

    for (size_t i = 0; i < num_frames; i++) {
        /* Sample-accurate MIDI dispatch (< 21 us jitter @ 48 kHz) */
        while (evt_idx < num_events && events[evt_idx].sample_offset <= i) {
            handle_midi_event_rt(&events[evt_idx++]);
        }
        if (s_playing) {
            float step_len = (s_cur_step & 1u) ? (1.0f - swing) : (1.0f + swing);
            s_step_phase += base_step_inc;
            if (s_step_phase >= step_len) {
                s_step_phase -= step_len;
                advance_sequencer_step();
            }
        }

        /* --- Track 0: VA-POLY (16 Iconic VA / Analog / Acid / Poly Synth Engines) --- */
        float s0 = 0.0f;
        if (!t_va->muted) {
            const nova_va_preset_t *vp = &g_nova_va_presets[t_va->voice_idx & 15u];
            float det = 1.0f + t_va->timbre * 0.014f * vp->detune_mul;
            float det3 = 1.0f - t_va->timbre * 0.011f * vp->detune_mul;
            for (int k = 0; k < VA_VOICES; k++) {
                va_voice_t *v = &s_va[k];
                if (!v->active) continue;
                float env = step_adsr(&v->env_st, &v->env, t_va);
                if (v->env_st == ENV_IDLE) { v->active = false; continue; }

                float dt1 = fminf(v->freq * s_inv_sr, 0.45f);
                float dt2 = fminf(v->freq * det * s_inv_sr, 0.45f);
                float dts = fminf(v->freq * (vp->mode == NOVA_VA_UNISON_3SAW ? det3 : 0.5f) * s_inv_sr, 0.45f);

                float o1 = (2.0f * v->ph1 - 1.0f) - poly_blep(v->ph1, dt1);
                float pw = 0.15f + 0.70f * t_va->shape;
                float p2 = v->ph2 + pw; if (p2 >= 1.0f) p2 -= 1.0f;
                float o2;
                float sub;
                if (vp->mode == NOVA_VA_UNISON_3SAW) {
                    o2  = (2.0f * v->ph2 - 1.0f) - poly_blep(v->ph2, dt2);
                    sub = ((2.0f * v->ph_sub - 1.0f) - poly_blep(v->ph_sub, dts)) * 0.55f;
                } else if (vp->mode == NOVA_VA_PWM_SUB) {
                    o1  = (v->ph1 < pw ? 1.0f : -1.0f) + poly_blep(v->ph1, dt1) - poly_blep(p2, dt1);
                    o2  = (2.0f * v->ph2 - 1.0f) - poly_blep(v->ph2, dt2);
                    sub = (v->ph_sub < 0.5f ? 1.0f : -1.0f) * vp->sub_lvl;
                } else if (vp->mode == NOVA_VA_PURE_SUB) {
                    o1  = p4_fast_sin_turns(v->ph1);
                    o2  = p4_fast_sin_turns(v->ph_sub) * 0.85f;
                    sub = ((2.0f * v->ph2 - 1.0f) - poly_blep(v->ph2, dt2)) * 0.25f * t_va->shape;
                } else if (vp->mode == NOVA_VA_WARM_BRASS) {
                    float tri = 4.0f * fabsf(v->ph1 - 0.5f) - 1.0f;
                    o1  = o1 * 0.65f + tri * 0.35f;
                    o2  = (2.0f * v->ph2 - 1.0f) - poly_blep(v->ph2, dt2);
                    sub = p4_fast_sin_turns(v->ph_sub) * vp->sub_lvl;
                } else {
                    o2  = (t_va->shape > 0.5f)
                        ? ((2.0f * v->ph2 - 1.0f) - poly_blep(v->ph2, dt2))
                        : ((v->ph2 < 0.5f ? 1.0f : -1.0f) + poly_blep(v->ph2, dt2) - poly_blep(p2, dt2));
                    sub = ((v->ph_sub < 0.5f) ? 1.0f : -1.0f) * vp->sub_lvl * t_va->shape;
                }

                v->ph1 += dt1; if (v->ph1 >= 1.0f) v->ph1 -= 1.0f;
                v->ph2 += dt2; if (v->ph2 >= 1.0f) v->ph2 -= 1.0f;
                v->ph_sub += dts; if (v->ph_sub >= 1.0f) v->ph_sub -= 1.0f;

                float raw = (o1 * 0.52f + o2 * 0.42f + sub * 0.45f) * v->vel;
                if (vp->drive > 1.2f) raw = p4_fast_tanhf(raw * vp->drive);
                float hp = raw - v->svf_lp - va_q * v->svf_bp;
                v->svf_bp = flush_denormal(v->svf_bp + va_f * hp);
                v->svf_lp = flush_denormal(v->svf_lp + va_f * v->svf_bp);
                float vo = v->svf_lp * env * 0.32f;
                if (v->steal_cnt > 0) {
                    vo += v->steal_hold * ((float)v->steal_cnt * (1.0f / 96.0f));
                    v->steal_cnt--;
                }
                v->last_out = vo;
                s0 += vo;
            }
            s0 *= t_va->volume;
            float a0 = fabsf(s0); if (a0 > pk0) pk0 = a0;
        }

        /* --- Track 1: FM-4OP (16 Iconic Volca FM / DX7 / TX81Z / Opsix / M1 Voices) --- */
        float s1 = 0.0f;
        if (!t_fm->muted) {
            const nova_fm_preset_t *fp = &g_nova_fm_presets[t_fm->voice_idx & 15u];
            float idx = 0.35f + t_fm->timbre * 4.2f;
            float r1 = fp->r1, r2 = fp->r2;
            float fb = fp->fb * (0.4f + t_fm->shape * 0.9f);
            for (int k = 0; k < FM_VOICES; k++) {
                fm_voice_t *v = &s_fm[k];
                if (!v->active) continue;
                float env = step_adsr(&v->env_st, &v->env, t_fm);
                if (v->env_st == ENV_IDLE) { v->active = false; continue; }
                v->mod_env = flush_denormal(v->mod_env * fp->mod_decay);
                float d0 = fminf(v->freq * s_inv_sr, 0.45f);
                float d1 = fminf(d0 * r1, 0.45f);
                float d2 = fminf(d0 * r2, 0.45f);
                float m2 = p4_fast_sin_turns(v->ph[2] + v->fb_prev * (fb * P4_FASTMATH_INV_2PI));
                v->fb_prev = m2;
                float car;
                if (fp->algo == NOVA_FM_ALGO_PARALLEL) {
                    /* Dual-carrier parallel (DX7 E.Piano, M1 Organ/Piano, Opsix Pad, Choir) */
                    float c1 = p4_fast_sin_turns(v->ph[0] + p4_fast_sin_turns(v->ph[1]) * idx * (0.55f * P4_FASTMATH_INV_2PI) * v->mod_env);
                    float c2 = p4_fast_sin_turns(v->ph[0] + m2 * idx * (0.45f * P4_FASTMATH_INV_2PI) * v->mod_env);
                    car = 0.55f * c1 + 0.45f * c2;
                } else {
                    /* 3-op series stack / metallic (Volca FM Bell, TX81Z LatelyBs, Tubular, Acid FM) */
                    float m1 = p4_fast_sin_turns(v->ph[1] + m2 * idx * (0.65f * P4_FASTMATH_INV_2PI) * v->mod_env);
                    car = p4_fast_sin_turns(v->ph[0] + m1 * idx * P4_FASTMATH_INV_2PI * v->mod_env);
                }
                v->ph[0] += d0; if (v->ph[0] >= 1.0f) v->ph[0] -= 1.0f;
                v->ph[1] += d1; if (v->ph[1] >= 1.0f) v->ph[1] -= 1.0f;
                v->ph[2] += d2; if (v->ph[2] >= 1.0f) v->ph[2] -= 1.0f;
                float fo = car * env * v->vel * 0.28f;
                if (v->steal_cnt > 0) {
                    fo += v->steal_hold * ((float)v->steal_cnt * (1.0f / 96.0f));
                    v->steal_cnt--;
                }
                v->last_out = fo;
                s1 += fo;
            }
            s1 *= t_fm->volume;
            float a1 = fabsf(s1); if (a1 > pk1) pk1 = a1;
        }

        /* --- Track 2: 15 Iconic Wavetable/Keys Engines + MicroSD WAV SAMPLER --- */
        float s2 = 0.0f;
        if (!t_smp->muted) {
            uint8_t wt_v = t_smp->voice_idx & 15u;
            const float *wt_tbl = (wt_v < 15u) ? s_wt_bank[wt_v] : NULL;
            bool loop = (t_smp->timbre > 0.35f);
            for (int k = 0; k < SMP_VOICES; k++) {
                smp_voice_t *v = &s_smp[k];
                if (!v->active) continue;
                float env = step_adsr(&v->env_st, &v->env, t_smp);
                if (v->env_st == ENV_IDLE) { v->active = false; continue; }
                float raw = 0.0f;
                if (wt_tbl) {
                    uint32_t i0 = (uint32_t)v->pos & (NOVA_WT_LEN - 1u);
                    uint32_t i1 = (i0 + 1u) & (NOVA_WT_LEN - 1u);
                    float frac = v->pos - (float)(uint32_t)v->pos;
                    raw = (wt_tbl[i0] + frac * (wt_tbl[i1] - wt_tbl[i0])) * v->vel;
                    v->pos += v->step;
                    if (v->pos >= (float)NOVA_WT_LEN) v->pos -= (float)NOVA_WT_LEN;
                } else if (smp_wav && smp_wav->pcm && smp_wav->num_frames > 2) {
                    uint32_t i0 = (uint32_t)v->pos;
                    if (i0 + 1 >= smp_wav->num_frames) {
                        if (loop) { v->pos = 0.0f; i0 = 0; }
                        else { v->active = false; continue; }
                    }
                    float frac = v->pos - (float)i0;
                    raw = (smp_wav->pcm[i0] * (1.0f - frac) + smp_wav->pcm[i0 + 1] * frac) * v->vel;
                    v->pos += v->step;
                } else {
                    v->active = false;
                    continue;
                }
                float hp = raw - v->svf_lp - smp_q * v->svf_bp;
                v->svf_bp = flush_denormal(v->svf_bp + smp_f * hp);
                v->svf_lp = flush_denormal(v->svf_lp + smp_f * v->svf_bp);
                s2 += v->svf_lp * env * 0.42f;
            }
            s2 *= t_smp->volume;
            float a2 = fabsf(s2); if (a2 > pk2) pk2 = a2;
        }

        /* --- Track 3: 16 Iconic Drum Machine Kits (Volca Beats, TR-808, TR-909, KR-55...) --- */
        float s3 = 0.0f;
        if (!t_drm->muted) {
            const nova_drum_kit_t *dk = &g_nova_drum_kits[t_drm->voice_idx & 15u];
            float pitch_mul = 0.75f + t_drm->shape * 0.50f;
            for (int l = 0; l < NOVA_NUM_DRUMS; l++) {
                drum_voice_t *d = &s_drums[l];
                if (!d->active) continue;
                if (dk->use_sd_kit && l < s_num_sd_drums && s_sd_drums[l].loaded) {
                    uint32_t idx = (uint32_t)d->pos;
                    if (idx >= s_sd_drums[l].num_frames) { d->active = false; continue; }
                    s3 += s_sd_drums[l].pcm[idx] * d->vel * 0.55f;
                    d->pos += 1.0f;
                } else {
                    float out = 0.0f;
                    if (l == 0) { /* Kit-tuned Kick */
                        float f = (dk->kick_f0 + dk->kick_sweep * d->pitch_env) * pitch_mul;
                        out = p4_fast_tanhf(p4_fast_sin_turns(d->phase) * dk->kick_drive) * d->env * 0.85f;
                        d->phase += f * s_inv_sr; if (d->phase >= 1.0f) d->phase -= 1.0f;
                        d->pitch_env *= 0.9965f;
                        d->env *= dk->kick_decay;
                    } else if (l == 1) { /* Kit-tuned Snare */
                        float body = p4_fast_sin_turns(d->phase) * d->pitch_env * (1.0f - dk->snare_snap * 0.5f);
                        float snap = fast_noise(&d->rng) * d->env * dk->snare_snap;
                        out = (body + snap) * 0.65f;
                        d->phase += (dk->snare_f0 * pitch_mul) * s_inv_sr; if (d->phase >= 1.0f) d->phase -= 1.0f;
                        d->pitch_env *= 0.9970f;
                        d->env *= dk->snare_decay;
                    } else if (l == 2 || l == 3) { /* Closed / Open Hat */
                        out = fast_noise(&d->rng) * d->env * 0.28f;
                        d->env *= (l == 2) ? dk->hat_ch_decay : dk->hat_oh_decay;
                    } else if (l == 4) { /* Clap */
                        out = fast_noise(&d->rng) * d->env * 0.42f;
                        d->env *= 0.9986f;
                    } else { /* Tom / Rim / Crash */
                        float f = ((l == 5) ? dk->tom_f0 : ((l == 6) ? dk->tom_f0 * 4.2f : dk->tom_f0 * 2.4f)) * pitch_mul;
                        out = (p4_fast_sin_turns(d->phase) * 0.6f + fast_noise(&d->rng) * (l == 7 ? 0.5f : 0.1f)) * d->env * 0.4f;
                        d->phase += f * s_inv_sr; if (d->phase >= 1.0f) d->phase -= 1.0f;
                        d->env *= (l == 7) ? 0.9994f : 0.9985f;
                    }
                    if (d->env < 0.002f) d->active = false;
                    s3 += out * d->vel;
                }
            }
            s3 *= t_drm->volume;
            float a3 = fabsf(s3); if (a3 > pk3) pk3 = a3;
        }

        /* --- Track 4: ACID-303 (Mono Resonant Squelch 303 w/ Portamento Slide) --- */
        float s4 = 0.0f;
        if (!t_acid->muted && s_acid.active) {
            float env = step_adsr(&s_acid.env_st, &s_acid.env, t_acid);
            if (s_acid.env_st == ENV_IDLE) {
                s_acid.active = false;
            } else {
                s_acid.freq += (s_acid.target_freq - s_acid.freq) * 0.0028f;
                s_acid.flt_env = flush_denormal(s_acid.flt_env * (0.9990f + t_acid->decay * 0.00085f));
                float dt = fminf(s_acid.freq * s_inv_sr, 0.45f);
                float saw = (2.0f * s_acid.ph - 1.0f) - poly_blep(s_acid.ph, dt);
                float sq  = (s_acid.ph < 0.5f ? 1.0f : -1.0f);
                float raw = (saw * t_acid->shape + sq * (1.0f - t_acid->shape)) * s_acid.vel;
                s_acid.ph += dt; if (s_acid.ph >= 1.0f) s_acid.ph -= 1.0f;
                float af = fminf(0.03f + (t_acid->cutoff * 0.35f + s_acid.flt_env * t_acid->timbre * 0.42f), 0.78f);
                float aq = 1.0f - t_acid->reso * 0.86f;
                float hp = raw - s_acid.svf_lp - aq * s_acid.svf_bp;
                s_acid.svf_bp = flush_denormal(s_acid.svf_bp + af * hp);
                s_acid.svf_lp = flush_denormal(s_acid.svf_lp + af * s_acid.svf_bp);
                s4 = p4_fast_tanhf(s_acid.svf_lp * 2.1f) * env * 0.45f * t_acid->volume;
                float a4 = fabsf(s4); if (a4 > pk4) pk4 = a4;
            }
        }

        /* --- Track 5: PLUCK-KS (4-Voice Karplus-Strong Plucked String) --- */
        float s5 = 0.0f;
        if (!t_plk->muted) {
            float bright = 0.25f + 0.65f * t_plk->cutoff;
            for (int k = 0; k < PLUCK_VOICES; k++) {
                pluck_voice_t *v = &s_pluck[k];
                if (!v->active) continue;
                float cur = v->buf[v->idx];
                float lp  = flush_denormal((cur * bright + v->prev * (1.0f - bright)) * v->damp);
                v->prev = cur;
                v->buf[v->idx] = lp;
                if (++v->idx >= v->len) v->idx = 0;
                s5 += cur * 0.42f;
                if (fabsf(cur) < 1e-4f && fabsf(v->prev) < 1e-4f) v->active = false;
            }
            s5 *= t_plk->volume;
            float a5 = fabsf(s5); if (a5 > pk5) pk5 = a5;
        }

        /* --- Track 6: CHORD-PAD (4-Voice 1-Finger Polyphonic Chord Pad) --- */
        float s6 = 0.0f;
        if (!t_chd->muted) {
            for (int k = 0; k < CHORD_VOICES; k++) {
                chord_voice_t *v = &s_chord[k];
                if (!v->active) continue;
                float env = step_adsr(&v->env_st, &v->env, t_chd);
                if (v->env_st == ENV_IDLE) { v->active = false; continue; }
                float sum = 0.0f;
                for (int n = 0; n < 4; n++) {
                    float dt = fminf(v->freq[n] * s_inv_sr, 0.45f);
                    float saw = (2.0f * v->ph[n] - 1.0f);
                    float tri = 4.0f * fabsf(v->ph[n] - 0.5f) - 1.0f;
                    sum += saw * t_chd->shape + tri * (1.0f - t_chd->shape);
                    v->ph[n] += dt; if (v->ph[n] >= 1.0f) v->ph[n] -= 1.0f;
                }
                float raw = sum * 0.25f * v->vel;
                float hp = raw - v->svf_lp - chd_q * v->svf_bp;
                v->svf_bp = flush_denormal(v->svf_bp + chd_f * hp);
                v->svf_lp = flush_denormal(v->svf_lp + chd_f * v->svf_bp);
                s6 += v->svf_lp * env * 0.36f;
            }
            s6 *= t_chd->volume;
            float a6 = fabsf(s6); if (a6 > pk6) pk6 = a6;
        }

        /* --- Track 7: PERC-FM (4-Voice Metallic FM Percussion) --- */
        float s7 = 0.0f;
        if (!t_prc->muted) {
            float fm_ratio = 1.41f + t_prc->shape * 3.1f;
            float fm_idx   = 0.6f + t_prc->timbre * 3.8f;
            float p_dec    = 0.9982f + t_prc->decay * 0.0014f;
            for (int k = 0; k < PERC_VOICES; k++) {
                perc_voice_t *v = &s_perc[k];
                if (!v->active) continue;
                float f = v->base_f * (1.0f + 1.8f * v->p_env);
                float mod = p4_fast_sin_turns(v->ph_m) * fm_idx * v->p_env;
                float car = p4_fast_sin_turns(v->ph_c + mod * P4_FASTMATH_INV_2PI);
                v->ph_c += f * s_inv_sr; if (v->ph_c >= 1.0f) v->ph_c -= 1.0f;
                v->ph_m += f * fm_ratio * s_inv_sr; if (v->ph_m >= 1.0f) v->ph_m -= 1.0f;
                v->p_env *= 0.9968f;
                v->env   *= p_dec;
                s7 += car * v->env * v->vel * 0.42f;
                if (v->env < 0.002f) v->active = false;
            }
            s7 *= t_prc->volume;
            float a7 = fabsf(s7); if (a7 > pk7) pk7 = a7;
        }

        /* Stereo Pan Mix (All 8 Tracks) */
        float mix_l = s0 * 0.85f + s1 * 0.65f + s2 * 0.90f + s3 * 0.85f + s4 * 0.82f + s5 * 0.65f + s6 * 0.90f + s7 * 0.72f;
        float mix_r = s0 * 0.75f + s1 * 0.90f + s2 * 0.65f + s3 * 0.85f + s4 * 0.82f + s5 * 0.90f + s6 * 0.65f + s7 * 0.88f;

        /* Stereo Ping-Pong Delay (PSRAM, soft-clipped feedback loop prevents runaway) */
        if (s_dly_l && s_dly_r && s_proj.delay_mix > 0.01f) {
            uint32_t ridx = (s_dly_idx + DELAY_MAX_SAMPLES - dly_samples) % DELAY_MAX_SAMPLES;
            float dl = flush_denormal(s_dly_l[ridx]);
            float dr = flush_denormal(s_dly_r[ridx]);
            s_dly_l[s_dly_idx] = p4_fast_tanhf(mix_l + dr * s_proj.delay_fb);
            s_dly_r[s_dly_idx] = p4_fast_tanhf(mix_r + dl * s_proj.delay_fb);
            s_dly_idx = (s_dly_idx + 1u) % DELAY_MAX_SAMPLES;
            mix_l += dl * s_proj.delay_mix;
            mix_r += dr * s_proj.delay_mix;
        }

        /* Stereo Schroeder Reverb (PSRAM, denormal-safe) */
        if (s_proj.reverb_mix > 0.01f && s_comb_l[0].buf) {
            float in_m = 0.5f * (mix_l + mix_r);
            float rl = 0.0f, rr = 0.0f;
            const float g = 0.78f;
            for (int c = 0; c < REV_COMBS; c++) {
                float yl = flush_denormal(s_comb_l[c].buf[s_comb_l[c].idx]);
                s_comb_l[c].lp = flush_denormal(yl * 0.72f + s_comb_l[c].lp * 0.28f);
                s_comb_l[c].buf[s_comb_l[c].idx] = in_m + s_comb_l[c].lp * g;
                if (++s_comb_l[c].idx >= s_comb_l[c].len) s_comb_l[c].idx = 0;
                rl += yl;

                float yr = flush_denormal(s_comb_r[c].buf[s_comb_r[c].idx]);
                s_comb_r[c].lp = flush_denormal(yr * 0.72f + s_comb_r[c].lp * 0.28f);
                s_comb_r[c].buf[s_comb_r[c].idx] = in_m + s_comb_r[c].lp * g;
                if (++s_comb_r[c].idx >= s_comb_r[c].len) s_comb_r[c].idx = 0;
                rr += yr;
            }
            rl *= 0.25f; rr *= 0.25f;
            for (int a = 0; a < REV_APS; a++) {
                float dl = flush_denormal(s_ap_l[a].buf[s_ap_l[a].idx]);
                float vl = flush_denormal(rl + dl * 0.5f);
                s_ap_l[a].buf[s_ap_l[a].idx] = vl;
                rl = dl - vl * 0.5f;
                if (++s_ap_l[a].idx >= s_ap_l[a].len) s_ap_l[a].idx = 0;

                float dr = flush_denormal(s_ap_r[a].buf[s_ap_r[a].idx]);
                float vr = flush_denormal(rr + dr * 0.5f);
                s_ap_r[a].buf[s_ap_r[a].idx] = vr;
                rr = dr - vr * 0.5f;
                if (++s_ap_r[a].idx >= s_ap_r[a].len) s_ap_r[a].idx = 0;
            }
            mix_l += rl * s_proj.reverb_mix * 0.75f;
            mix_r += rr * s_proj.reverb_mix * 0.75f;
        }

        /* Master Drive + Soft-Clip */
        float drv = 1.0f + s_proj.drive * 2.2f;
        float out_l = p4_fast_tanhf(mix_l * drv);
        float out_r = p4_fast_tanhf(mix_r * drv);
        left[i]  = out_l;
        right[i] = out_r;

        /* Capture oscilloscope @ 1/4 decimation */
        if ((++s_scope_decim & 3) == 0) {
            s_scope[s_scope_pos] = (int8_t)((out_l + out_r) * 60.0f);
            if (++s_scope_pos >= NOVA_SCOPE_LEN) s_scope_pos = 0;
        }
    }

    /* Drain any trailing events whose offset exceeded num_frames */
    while (evt_idx < num_events) {
        handle_midi_event_rt(&events[evt_idx++]);
    }

    /* Sidechain ducking envelope from Drums track (Track 3) + PSRAM Granular Cloud FX */
    if (s_sc_duck > 0.01f && pk3 > 0.05f) {
        float duck = 1.0f - (pk3 * s_sc_duck * 0.65f);
        if (duck < 0.25f) duck = 0.25f;
        for (size_t i = 0; i < num_frames; i++) {
            left[i]  *= duck;
            right[i] *= duck;
        }
    }
    if (s_gran_mix > 0.01f || s_gran_freeze) {
        p4_profiler_begin(&s_prof, s_prof_gran);
        p4_granular_process(&s_gran, left, right, left, right, (uint32_t)num_frames);
        p4_profiler_end(&s_prof, s_prof_gran);
    }

    if (pk0 > s_trk_peak[0]) s_trk_peak[0] = pk0;
    if (pk1 > s_trk_peak[1]) s_trk_peak[1] = pk1;
    if (pk2 > s_trk_peak[2]) s_trk_peak[2] = pk2;
    if (pk3 > s_trk_peak[3]) s_trk_peak[3] = pk3;
    if (pk4 > s_trk_peak[4]) s_trk_peak[4] = pk4;
    if (pk5 > s_trk_peak[5]) s_trk_peak[5] = pk5;
    if (pk6 > s_trk_peak[6]) s_trk_peak[6] = pk6;
    if (pk7 > s_trk_peak[7]) s_trk_peak[7] = pk7;

    /* Lock-free Direct-to-SD Stereo WAV Tape Recorder + USB Audio Class digital tap */
    p4_sd_tape_push(left, right, num_frames);
    p4_usb_audio_push_tx(left, right, (uint32_t)num_frames);
    p4_profiler_commit_block(&s_prof, (uint32_t)s_prof.slots[s_prof_gran].last_us);
}
