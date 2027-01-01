#include "nova_fx_rack.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "p4synth/p4_fastmath.h"

#define FX_DELAY_MAX   48000u  /* 1.0s stereo delay in PSRAM */
#define FX_CHORUS_MAX   4096u  /* ~85ms stereo mod delay in SRAM (Chorus/Flanger/Rotary/Vibrato) */
#define FX_COMB_MAX     1024u  /* Slot 1 Comb resonator */
#define FX_SHIM_MAX     4096u  /* Pitch-shift grain buffer (PSRAM) */
#define FX_REV_COMBS       4
#define FX_REV_APS         2

static const uint16_t s_comb_lens_l[FX_REV_COMBS] = { 1687, 1601, 2053, 2251 };
static const uint16_t s_comb_lens_r[FX_REV_COMBS] = { 1709, 1627, 2081, 2273 };
static const uint16_t s_ap_lens_l[FX_REV_APS]     = { 347, 113 };
static const uint16_t s_ap_lens_r[FX_REV_APS]     = { 359, 127 };

static const nova_fx_slot_meta_t s_meta[NOVA_FX_NUM_SLOTS] = {
    [NOVA_FX_SLOT_FILTER] = {
        .slot_short = "FLT/PIT",
        .slot_title = "FILTER & PITCH",
        .type_names = {
            "AUTO-WAH", "RESO SVF", "SUB OCTAVE", "HPF SWEEP",
            "FORMANT",  "COMB RESO","STEP FLT",   "PITCH SHFT"
        },
        .param_names = {
            { "SENS",   "RESO",   "BASE",   "MIX" },
            { "CUTOFF", "RESO",   "LFO",    "MIX" },
            { "SUB LVL","TONE",   "OCT +1", "MIX" },
            { "CUTOFF", "RESO",   "LFO",    "MIX" },
            { "VOWEL",  "RESO",   "SHIFT",  "MIX" },
            { "PITCH",  "FEEDBK", "DAMP",   "MIX" },
            { "RATE",   "RESO",   "RANGE",  "MIX" },
            { "SEMI",   "WINDOW", "TONE",   "MIX" },
        },
    },
    [NOVA_FX_SLOT_DYN] = {
        .slot_short = "DYNAMICS",
        .slot_title = "DYNAMICS",
        .type_names = {
            "OPTO COMP", "PUMP DUCK", "TRANSIENT", "OTT CRUSH",
            "NOISE GATE","BRICK LIM", "LO-FI COMP","STEREO WID"
        },
        .param_names = {
            { "THRESH", "RATIO",  "RELEASE","MAKEUP" },
            { "DEPTH",  "RELEASE","CURVE",  "MIX" },
            { "PUNCH",  "SUSTAIN","CEIL",   "OUTPUT" },
            { "DEPTH",  "THRESH", "BRIGHT", "MIX" },
            { "THRESH", "HOLD",   "RELEASE","FLOOR" },
            { "DRIVE",  "CEIL",   "RELEASE","OUTPUT" },
            { "SQUASH", "PUMP",   "WARMTH", "MIX" },
            { "WIDTH",  "BASS M", "PRES",   "OUTPUT" },
        },
    },
    [NOVA_FX_SLOT_GAIN] = {
        .slot_short = "GAIN",
        .slot_title = "GAIN & SATURATION",
        .type_names = {
            "TAPE WARM", "TUBE DIST", "SYNTH FUZZ", "BITCRUSH",
            "WAVEFOLD",  "ACID CLIP", "RECTIFIER",  "SCREAMER"
        },
        .param_names = {
            { "DRIVE",  "WARMTH", "BIAS",   "MIX" },
            { "GAIN",   "TONE",   "CRUNCH", "MIX" },
            { "FUZZ",   "FOLD",   "TONE",   "MIX" },
            { "BITS",   "RATE",   "TONE",   "MIX" },
            { "FOLD",   "SYMM",   "TONE",   "MIX" },
            { "DRIVE",  "ACID",   "TONE",   "MIX" },
            { "DRIVE",  "OCTAVE", "TONE",   "MIX" },
            { "DRIVE",  "MID",    "TONE",   "MIX" },
        },
    },
    [NOVA_FX_SLOT_MOD] = {
        .slot_short = "MOD",
        .slot_title = "MODULATION",
        .type_names = {
            "JUNO CHOR", "JET FLANG", "PHASER 6S", "RING MOD",
            "AUTO-PAN",  "ROTARY",    "VIBRATO",   "TRANCE GT"
        },
        .param_names = {
            { "RATE",   "DEPTH",  "WIDTH",  "MIX" },
            { "RATE",   "DEPTH",  "FEEDBK", "MIX" },
            { "RATE",   "DEPTH",  "FEEDBK", "MIX" },
            { "FREQ",   "LFO",    "TONE",   "MIX" },
            { "RATE",   "DEPTH",  "SHAPE",  "WIDTH" },
            { "SPEED",  "DEPTH",  "DRIVE",  "MIX" },
            { "RATE",   "DEPTH",  "DRIFT",  "MIX" },
            { "RATE",   "GATE",   "SMOOTH", "DEPTH" },
        },
    },
    [NOVA_FX_SLOT_DELAY] = {
        .slot_short = "DELAY",
        .slot_title = "STEREO DELAY",
        .type_names = {
            "PING-PONG", "TAPE ECHO", "DUB SLAP",  "MULTI-TAP",
            "REVERSE",   "PITCH DLY", "LO-FI DLY", "FREEZE DLY"
        },
        .param_names = {
            { "TIME",   "FEEDBK", "DAMP",   "MIX" },
            { "TIME",   "FEEDBK", "WOW",    "MIX" },
            { "SLAP MS","FEEDBK", "FILTER", "MIX" },
            { "TIME",   "FEEDBK", "SPREAD", "MIX" },
            { "TIME",   "FEEDBK", "TONE",   "MIX" },
            { "TIME",   "FEEDBK", "SHIFT",  "MIX" },
            { "TIME",   "FEEDBK", "CRUSH",  "MIX" },
            { "TIME",   "HOLD",   "FILTER", "MIX" },
        },
    },
    [NOVA_FX_SLOT_REVERB] = {
        .slot_short = "REVERB",
        .slot_title = "SPACE & REVERB",
        .type_names = {
            "HALL",      "SHIMMER",   "CLOUD",     "PLATE",
            "DARK CAVE", "SPRING",    "GATED REV", "BLACKHOLE"
        },
        .param_names = {
            { "SIZE",   "DAMP",   "PRE-DLY","MIX" },
            { "DECAY",  "SHIMMER","TONE",   "MIX" },
            { "SIZE",   "DENSITY","DIFFUSE","MIX" },
            { "DECAY",  "BRIGHT", "DENSITY","MIX" },
            { "SIZE",   "DARK",   "SUB",    "MIX" },
            { "DECAY",  "BOING",  "TONE",   "MIX" },
            { "SIZE",   "GATE",   "BRIGHT", "MIX" },
            { "SIZE",   "MOD",    "SHIMMER","MIX" },
        },
    },
};

typedef struct {
    float   *buf;
    uint16_t len;
    uint16_t idx;
    float    lp;
} fx_comb_t;

typedef struct {
    float   *buf;
    uint16_t len;
    uint16_t idx;
} fx_ap_t;

static volatile uint8_t s_selected_slot = NOVA_FX_SLOT_MOD;
static nova_fx_slot_state_t s_slots[NOVA_FX_NUM_SLOTS];

static float s_sr     = 48000.0f;
static float s_inv_sr = 1.0f / 48000.0f;

/* Slot 1: Filter / Pitch DSP state */
static float    s_flt_lp_l = 0, s_flt_bp_l = 0, s_flt_lp_r = 0, s_flt_bp_r = 0;
static float    s_flt2_lp_l = 0, s_flt2_bp_l = 0, s_flt2_lp_r = 0, s_flt2_bp_r = 0;
static float    s_flt_env = 0, s_flt_lfo = 0, s_sh_val = 0.5f;
static uint32_t s_rng = 0x12345678u;
static float    s_oct_prev = 0, s_oct_flip = 1.0f, s_oct_lp = 0, s_oct_up_lp = 0;
static float    s_comb_res_l[FX_COMB_MAX], s_comb_res_r[FX_COMB_MAX];
static uint32_t s_comb_res_idx = 0;
static float   *s_pit_buf_l = NULL, *s_pit_buf_r = NULL;
static uint32_t s_pit_w = 0;
static float    s_pit_r1 = 0.0f, s_pit_r2 = (float)(FX_SHIM_MAX / 2);

/* Slot 2: Dynamics DSP state */
static float s_comp_env = 0, s_duck_env = 0;
static float s_tr_fast = 0, s_tr_slow = 0;
static float s_gate_env = 1.0f, s_lofi_lp_l = 0, s_lofi_lp_r = 0;
static float s_bass_lp_m = 0, s_bass_lp_s = 0;

/* Slot 3: Gain / Bitcrush DSP state */
static float s_gain_lp_l = 0, s_gain_lp_r = 0;
static float s_scr_hp_l = 0, s_scr_hp_r = 0;
static float s_bc_hold_l = 0, s_bc_hold_r = 0, s_bc_ph = 0;

/* Slot 4: Modulation DSP state (Chorus / Flanger / 6-Stage Phaser / Ring / Pan / Rotary / Vibrato / Gate) */
static float    s_mod_buf_l[FX_CHORUS_MAX];
static float    s_mod_buf_r[FX_CHORUS_MAX];
static uint32_t s_mod_idx = 0;
static float    s_mod_lfo = 0, s_mod_lfo2 = 0, s_ring_ph = 0;
static float    s_ph_l[6] = {0}, s_ph_r[6] = {0};
static float    s_ph_fb_l = 0, s_ph_fb_r = 0;
static float    s_flg_fb_l = 0, s_flg_fb_r = 0;
static float    s_gate_sm = 1.0f;

/* Slot 5: Stereo Delay DSP state (PSRAM) */
static float   *s_dly_l = NULL, *s_dly_r = NULL;
static uint32_t s_dly_idx = 0;
static float    s_dly_lp_l = 0, s_dly_lp_r = 0;
static float    s_dly_wow_ph = 0, s_dly_rev_ph = 0;
static float    s_dly_pit_r = 0;

/* Slot 6: Stereo Reverb + Shimmer + Mod DSP state (PSRAM) */
static fx_comb_t s_comb_l[FX_REV_COMBS], s_comb_r[FX_REV_COMBS];
static fx_ap_t   s_ap_l[FX_REV_APS],     s_ap_r[FX_REV_APS];
static float    *s_shim_buf = NULL;
static uint32_t  s_shim_w = 0;
static float     s_shim_r1 = 0.0f, s_shim_r2 = (float)(FX_SHIM_MAX / 2);
static float     s_rev_gate_env = 0.0f, s_rev_mod_ph = 0.0f;

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline float flush_dn(float x)
{
    return (fabsf(x) < 1e-20f) ? 0.0f : x;
}

static inline float read_ring_lerp(const float *buf, uint32_t mask, uint32_t widx, float delay_samps)
{
    if (delay_samps < 1.0f) delay_samps = 1.0f;
    uint32_t d0 = (uint32_t)delay_samps;
    float frac = delay_samps - (float)d0;
    uint32_t i0 = (widx - d0) & mask;
    uint32_t i1 = (i0 - 1u) & mask;
    return buf[i0] + (buf[i1] - buf[i0]) * frac;
}

void nova_fx_rack_init(uint32_t sample_rate)
{
    s_sr     = (sample_rate > 0) ? (float)sample_rate : 48000.0f;
    s_inv_sr = 1.0f / s_sr;

    /* Bold, musical synth defaults */
    s_slots[NOVA_FX_SLOT_FILTER] = (nova_fx_slot_state_t){
        .enabled = false, .type = 1, .p = { 0.62f, 0.45f, 0.25f, 0.80f }
    };
    s_slots[NOVA_FX_SLOT_DYN] = (nova_fx_slot_state_t){
        .enabled = true,  .type = 0, .p = { 0.55f, 0.45f, 0.35f, 0.58f }
    };
    s_slots[NOVA_FX_SLOT_GAIN] = (nova_fx_slot_state_t){
        .enabled = true,  .type = 0, .p = { 0.22f, 0.70f, 0.35f, 0.85f }
    };
    s_slots[NOVA_FX_SLOT_MOD] = (nova_fx_slot_state_t){
        .enabled = true,  .type = 0, .p = { 0.32f, 0.65f, 0.82f, 0.62f }
    };
    s_slots[NOVA_FX_SLOT_DELAY] = (nova_fx_slot_state_t){
        .enabled = true,  .type = 0, .p = { 0.42f, 0.45f, 0.55f, 0.28f }
    };
    s_slots[NOVA_FX_SLOT_REVERB] = (nova_fx_slot_state_t){
        .enabled = true,  .type = 0, .p = { 0.65f, 0.40f, 0.20f, 0.28f }
    };

    memset(s_mod_buf_l, 0, sizeof(s_mod_buf_l));
    memset(s_mod_buf_r, 0, sizeof(s_mod_buf_r));
    memset(s_comb_res_l, 0, sizeof(s_comb_res_l));
    memset(s_comb_res_r, 0, sizeof(s_comb_res_r));

    if (!s_dly_l) {
        s_dly_l = (float *)heap_caps_calloc(FX_DELAY_MAX, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_dly_r = (float *)heap_caps_calloc(FX_DELAY_MAX, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_pit_buf_l) {
        s_pit_buf_l = (float *)heap_caps_calloc(FX_SHIM_MAX, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_pit_buf_r = (float *)heap_caps_calloc(FX_SHIM_MAX, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_comb_l[0].buf) {
        for (int c = 0; c < FX_REV_COMBS; c++) {
            s_comb_l[c].len = s_comb_lens_l[c];
            s_comb_l[c].buf = (float *)heap_caps_calloc(s_comb_l[c].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            s_comb_r[c].len = s_comb_lens_r[c];
            s_comb_r[c].buf = (float *)heap_caps_calloc(s_comb_r[c].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        for (int a = 0; a < FX_REV_APS; a++) {
            s_ap_l[a].len = s_ap_lens_l[a];
            s_ap_l[a].buf = (float *)heap_caps_calloc(s_ap_l[a].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            s_ap_r[a].len = s_ap_lens_r[a];
            s_ap_r[a].buf = (float *)heap_caps_calloc(s_ap_r[a].len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
    }
    if (!s_shim_buf) {
        s_shim_buf = (float *)heap_caps_calloc(FX_SHIM_MAX, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
}

void nova_fx_rack_get_snapshot(nova_fx_rack_snapshot_t *out)
{
    if (!out) return;
    out->selected_slot = s_selected_slot;
    memcpy(out->slots, s_slots, sizeof(s_slots));
}

const nova_fx_slot_meta_t *nova_fx_rack_get_meta(uint8_t slot)
{
    if (slot >= NOVA_FX_NUM_SLOTS) slot = 0;
    return &s_meta[slot];
}

void nova_fx_rack_select_slot(uint8_t slot)
{
    if (slot < NOVA_FX_NUM_SLOTS) s_selected_slot = slot;
}

void nova_fx_rack_step_slot(int delta)
{
    int n = ((int)s_selected_slot + delta) % NOVA_FX_NUM_SLOTS;
    if (n < 0) n += NOVA_FX_NUM_SLOTS;
    s_selected_slot = (uint8_t)n;
}

void nova_fx_rack_toggle_slot(uint8_t slot)
{
    if (slot < NOVA_FX_NUM_SLOTS) s_slots[slot].enabled = !s_slots[slot].enabled;
}

void nova_fx_rack_set_enabled(uint8_t slot, bool enabled)
{
    if (slot < NOVA_FX_NUM_SLOTS) s_slots[slot].enabled = enabled;
}

void nova_fx_rack_set_type(uint8_t slot, uint8_t type)
{
    if (slot < NOVA_FX_NUM_SLOTS && type < NOVA_FX_NUM_TYPES) {
        s_slots[slot].type = type;
    }
}

void nova_fx_rack_step_type(uint8_t slot, int delta)
{
    if (slot >= NOVA_FX_NUM_SLOTS) return;
    int t = ((int)s_slots[slot].type + delta) % NOVA_FX_NUM_TYPES;
    if (t < 0) t += NOVA_FX_NUM_TYPES;
    s_slots[slot].type = (uint8_t)t;
}

void nova_fx_rack_set_param(uint8_t slot, uint8_t param_idx, float val)
{
    if (slot < NOVA_FX_NUM_SLOTS && param_idx < NOVA_FX_NUM_PARAMS) {
        s_slots[slot].p[param_idx] = clamp01(val);
    }
}

void nova_fx_rack_step_param(uint8_t slot, uint8_t param_idx, float delta)
{
    if (slot < NOVA_FX_NUM_SLOTS && param_idx < NOVA_FX_NUM_PARAMS) {
        s_slots[slot].p[param_idx] = clamp01(s_slots[slot].p[param_idx] + delta);
    }
}

void nova_fx_rack_format_param(uint8_t slot, uint8_t type, uint8_t param_idx,
                               float val, char *buf, size_t buf_sz)
{
    val = clamp01(val);
    if (slot == NOVA_FX_SLOT_FILTER && (type == 1 || type == 3) && param_idx == 0) {
        float hz = 80.0f * powf(100.0f, val);
        if (hz >= 1000.0f) snprintf(buf, buf_sz, "%.1fkHz", hz * 0.001f);
        else               snprintf(buf, buf_sz, "%dHz", (int)hz);
    } else if (slot == NOVA_FX_SLOT_FILTER && type == 7 && param_idx == 0) {
        int st = (int)roundf((val - 0.5f) * 24.0f);
        snprintf(buf, buf_sz, "%+dST", st);
    } else if (slot == NOVA_FX_SLOT_GAIN && type == 3 && param_idx == 0) {
        int bits = 2 + (int)((1.0f - val) * 10.0f);
        snprintf(buf, buf_sz, "%dBIT", bits);
    } else if (slot == NOVA_FX_SLOT_MOD && param_idx == 0) {
        if (type == 3) {
            float hz = 25.0f + val * val * 1600.0f;
            snprintf(buf, buf_sz, "%dHz", (int)hz);
        } else {
            float hz = 0.15f + val * val * 12.0f;
            snprintf(buf, buf_sz, "%.1fHz", hz);
        }
    } else if (slot == NOVA_FX_SLOT_DELAY && param_idx == 0) {
        int ms = (type == 2) ? (30 + (int)(val * 170.0f)) : (70 + (int)(val * 730.0f));
        snprintf(buf, buf_sz, "%dms", ms);
    } else if (slot == NOVA_FX_SLOT_DYN && type == 0 && param_idx == 1) {
        snprintf(buf, buf_sz, "%.1f:1", 1.5f + val * 8.5f);
    } else {
        snprintf(buf, buf_sz, "%3d%%", (int)(val * 100.0f + 0.5f));
    }
}

void nova_fx_rack_process(float *left, float *right, size_t num_frames,
                          float bpm, float drum_peak)
{
    const nova_fx_slot_state_t s0 = s_slots[NOVA_FX_SLOT_FILTER];
    const nova_fx_slot_state_t s1 = s_slots[NOVA_FX_SLOT_DYN];
    const nova_fx_slot_state_t s2 = s_slots[NOVA_FX_SLOT_GAIN];
    const nova_fx_slot_state_t s3 = s_slots[NOVA_FX_SLOT_MOD];
    const nova_fx_slot_state_t s4 = s_slots[NOVA_FX_SLOT_DELAY];
    const nova_fx_slot_state_t s5 = s_slots[NOVA_FX_SLOT_REVERB];

    uint32_t dly_samps = 12000u;
    if (s4.enabled && s_dly_l && s_dly_r) {
        dly_samps = (s4.type == 2)
            ? (uint32_t)((0.030f + s4.p[0] * 0.170f) * s_sr)
            : (uint32_t)((0.070f + s4.p[0] * 0.730f) * s_sr);
        if (dly_samps < 256u) dly_samps = 256u;
        if (dly_samps >= FX_DELAY_MAX - 16u) dly_samps = FX_DELAY_MAX - 16u;
    }

    float duck_target = 1.0f;
    if (s1.enabled && s1.type == 1) {
        float trig = (drum_peak > 0.04f) ? drum_peak : 0.0f;
        duck_target = 1.0f - trig * (s1.p[0] * 0.85f);
        if (duck_target < 0.12f) duck_target = 0.12f;
    }

    /* Precompute pitch shift ratio for Slot 1 Type 7 */
    float pit_ratio = 1.0f;
    if (s0.enabled && s0.type == 7) {
        float st = (s0.p[0] - 0.5f) * 24.0f;
        pit_ratio = powf(2.0f, st / 12.0f);
    }
    (void)bpm;

    for (size_t i = 0; i < num_frames; i++) {
        float l = left[i];
        float r = right[i];

        /* ==================================================================
         * SLOT 1: FILTER / PITCH (8 Synth Algorithms)
         * ================================================================== */
        if (s0.enabled) {
            float dry_l = l, dry_r = r;
            float mix = s0.p[3];

            if (s0.type == 0 || s0.type == 1 || s0.type == 3 || s0.type == 6) {
                /* 0: AUTO-WAH | 1: RESO SVF | 3: HPF SWEEP | 6: STEP FLT (S&H) */
                float f_norm;
                if (s0.type == 0) {
                    float a = 0.5f * (fabsf(l) + fabsf(r));
                    s_flt_env += (a > s_flt_env ? 0.045f : 0.003f) * (a - s_flt_env);
                    f_norm = clamp01(0.08f + s0.p[2] * 0.38f + s_flt_env * (1.4f + s0.p[0] * 4.5f));
                } else if (s0.type == 6) {
                    float hz = 1.0f + s0.p[0] * 18.0f;
                    s_flt_lfo += hz * s_inv_sr;
                    if (s_flt_lfo >= 1.0f) {
                        s_flt_lfo -= 1.0f;
                        s_rng = s_rng * 1664525u + 1013904223u;
                        s_sh_val = (float)(s_rng >> 16) / 65535.0f;
                    }
                    f_norm = clamp01(0.12f + s_sh_val * (0.25f + s0.p[2] * 0.72f));
                } else {
                    float lfo_hz = 0.1f + s0.p[2] * s0.p[2] * 8.0f;
                    s_flt_lfo += lfo_hz * s_inv_sr;
                    if (s_flt_lfo >= 1.0f) s_flt_lfo -= 1.0f;
                    float mod = (s0.p[2] > 0.03f) ? (p4_fast_sin_turns(s_flt_lfo) * 0.24f) : 0.0f;
                    f_norm = clamp01(s0.p[0] + mod);
                }
                float f = 0.022f + f_norm * f_norm * 0.70f;
                float q = 0.90f - s0.p[1] * 0.80f;

                float hp_l = l - s_flt_lp_l - q * s_flt_bp_l;
                s_flt_bp_l = flush_dn(p4_fast_tanhf(s_flt_bp_l + f * hp_l));
                s_flt_lp_l = flush_dn(s_flt_lp_l + f * s_flt_bp_l);

                float hp_r = r - s_flt_lp_r - q * s_flt_bp_r;
                s_flt_bp_r = flush_dn(p4_fast_tanhf(s_flt_bp_r + f * hp_r));
                s_flt_lp_r = flush_dn(s_flt_lp_r + f * s_flt_bp_r);

                float wl = (s0.type == 3) ? hp_l : ((s0.type == 0) ? (s_flt_bp_l * 1.6f + s_flt_lp_l * 0.4f) : s_flt_lp_l);
                float wr = (s0.type == 3) ? hp_r : ((s0.type == 0) ? (s_flt_bp_r * 1.6f + s_flt_lp_r * 0.4f) : s_flt_lp_r);
                l = dry_l * (1.0f - mix) + wl * mix;
                r = dry_r * (1.0f - mix) + wr * mix;
            } else if (s0.type == 2) {
                /* 2: SUB OCTAVE + OCTAVE UP */
                float mono = 0.5f * (l + r);
                if (s_oct_prev <= 0.0f && mono > 0.0f) s_oct_flip = -s_oct_flip;
                s_oct_prev = mono;
                float env = fabsf(mono);
                float lp_c = 0.03f + s0.p[1] * 0.14f;
                s_oct_lp = flush_dn(s_oct_lp + lp_c * (s_oct_flip * env - s_oct_lp));
                s_oct_up_lp = flush_dn(s_oct_up_lp + 0.18f * (env - s_oct_up_lp));
                float add = s_oct_lp * (s0.p[0] * 1.35f) + (env - s_oct_up_lp) * (s0.p[2] * 1.1f);
                l = dry_l + add * mix;
                r = dry_r + add * mix;
            } else if (s0.type == 4) {
                /* 4: DUAL-PEAK VOWEL FORMANT (A-E-I-O-U) */
                float v = s0.p[0];
                float sh = 0.7f + s0.p[2] * 0.7f;
                float f1 = (0.04f + 0.06f * (1.0f - fabsf(v - 0.5f) * 2.0f)) * sh;
                float f2 = (0.12f + v * 0.26f) * sh;
                if (f1 > 0.45f) f1 = 0.45f;
                if (f2 > 0.68f) f2 = 0.68f;
                float q = 0.35f - s0.p[1] * 0.24f;
                float hp1l = l - s_flt_lp_l - q * s_flt_bp_l;
                s_flt_bp_l = flush_dn(p4_fast_tanhf(s_flt_bp_l + f1 * hp1l));
                s_flt_lp_l = flush_dn(s_flt_lp_l + f1 * s_flt_bp_l);
                float hp1r = r - s_flt_lp_r - q * s_flt_bp_r;
                s_flt_bp_r = flush_dn(p4_fast_tanhf(s_flt_bp_r + f1 * hp1r));
                s_flt_lp_r = flush_dn(s_flt_lp_r + f1 * s_flt_bp_r);

                float hp2l = l - s_flt2_lp_l - q * s_flt2_bp_l;
                s_flt2_bp_l = flush_dn(p4_fast_tanhf(s_flt2_bp_l + f2 * hp2l));
                s_flt2_lp_l = flush_dn(s_flt2_lp_l + f2 * s_flt2_bp_l);
                float hp2r = r - s_flt2_lp_r - q * s_flt2_bp_r;
                s_flt2_bp_r = flush_dn(p4_fast_tanhf(s_flt2_bp_r + f2 * hp2r));
                s_flt2_lp_r = flush_dn(s_flt2_lp_r + f2 * s_flt2_bp_r);

                float wl = (s_flt_bp_l + s_flt2_bp_l * 0.85f) * 1.15f;
                float wr = (s_flt_bp_r + s_flt2_bp_r * 0.85f) * 1.15f;
                l = dry_l * (1.0f - mix) + wl * mix;
                r = dry_r * (1.0f - mix) + wr * mix;
            } else if (s0.type == 5) {
                /* 5: TUNED METALLIC COMB RESONATOR */
                uint32_t d = 32u + (uint32_t)((1.0f - s0.p[0]) * 680.0f);
                uint32_t ridx = (s_comb_res_idx + FX_COMB_MAX - d) & (FX_COMB_MAX - 1u);
                float cl = flush_dn(s_comb_res_l[ridx]);
                float cr = flush_dn(s_comb_res_r[ridx]);
                float fb = s0.p[1] * 0.90f;
                float dm = 0.25f + (1.0f - s0.p[2]) * 0.70f;
                s_flt_lp_l = flush_dn(s_flt_lp_l + dm * (cl - s_flt_lp_l));
                s_flt_lp_r = flush_dn(s_flt_lp_r + dm * (cr - s_flt_lp_r));
                s_comb_res_l[s_comb_res_idx] = p4_fast_tanhf(l + s_flt_lp_l * fb);
                s_comb_res_r[s_comb_res_idx] = p4_fast_tanhf(r + s_flt_lp_r * fb);
                s_comb_res_idx = (s_comb_res_idx + 1u) & (FX_COMB_MAX - 1u);
                l = dry_l * (1.0f - mix * 0.5f) + s_flt_lp_l * mix;
                r = dry_r * (1.0f - mix * 0.5f) + s_flt_lp_r * mix;
            } else if (s_pit_buf_l && s_pit_buf_r) {
                /* 7: STEREO PITCH SHIFTER (-12..+12 ST) */
                s_pit_buf_l[s_pit_w] = l;
                s_pit_buf_r[s_pit_w] = r;
                s_pit_w = (s_pit_w + 1u) & (FX_SHIM_MAX - 1u);
                s_pit_r1 += pit_ratio; if (s_pit_r1 >= (float)FX_SHIM_MAX) s_pit_r1 -= (float)FX_SHIM_MAX;
                s_pit_r2 += pit_ratio; if (s_pit_r2 >= (float)FX_SHIM_MAX) s_pit_r2 -= (float)FX_SHIM_MAX;
                float d1 = (float)((s_pit_w + FX_SHIM_MAX - (uint32_t)s_pit_r1) & (FX_SHIM_MAX - 1u)) / (float)FX_SHIM_MAX;
                float w1 = 1.0f - fabsf(2.0f * d1 - 1.0f);
                float w2 = 1.0f - w1;
                float wl = s_pit_buf_l[(uint32_t)s_pit_r1] * w1 + s_pit_buf_l[(uint32_t)s_pit_r2] * w2;
                float wr = s_pit_buf_r[(uint32_t)s_pit_r1] * w1 + s_pit_buf_r[(uint32_t)s_pit_r2] * w2;
                float lp_c = 0.12f + s0.p[2] * 0.85f;
                s_flt_lp_l = flush_dn(s_flt_lp_l + lp_c * (wl - s_flt_lp_l));
                s_flt_lp_r = flush_dn(s_flt_lp_r + lp_c * (wr - s_flt_lp_r));
                l = dry_l * (1.0f - mix) + s_flt_lp_l * mix;
                r = dry_r * (1.0f - mix) + s_flt_lp_r * mix;
            }
        }

        /* ==================================================================
         * SLOT 2: DYNAMICS (8 Synth Algorithms)
         * ================================================================== */
        if (s1.enabled) {
            if (s1.type == 0) {
                /* 0: OPTO COMP */
                float lvl = 0.5f * (fabsf(l) + fabsf(r));
                float rel_c = 0.0004f + (1.0f - s1.p[2]) * 0.004f;
                s_comp_env += (lvl > s_comp_env ? 0.015f : rel_c) * (lvl - s_comp_env);
                float thr = 0.10f + (1.0f - s1.p[0]) * 0.65f;
                float ratio = 1.5f + s1.p[1] * 8.5f;
                float gain = (s_comp_env > thr) ? ((thr + (s_comp_env - thr) / ratio) / (s_comp_env + 1e-6f)) : 1.0f;
                float makeup = 0.85f + s1.p[3] * 1.25f;
                l *= gain * makeup; r *= gain * makeup;
            } else if (s1.type == 1) {
                /* 1: PUMP DUCK */
                float rel_c = 0.0005f + (1.0f - s1.p[1]) * 0.006f;
                s_duck_env += (duck_target < s_duck_env ? 0.07f : rel_c) * (duck_target - s_duck_env);
                float g = 1.0f - s1.p[3] * (1.0f - s_duck_env);
                l *= g; r *= g;
            } else if (s1.type == 2) {
                /* 2: TRANSIENT SHAPER */
                float a = 0.5f * (fabsf(l) + fabsf(r));
                s_tr_fast += (a > s_tr_fast ? 0.09f : 0.008f) * (a - s_tr_fast);
                s_tr_slow += (a > s_tr_slow ? 0.004f : 0.0015f) * (a - s_tr_slow);
                float diff = s_tr_fast - s_tr_slow;
                float punch = 1.0f + (s1.p[0] - 0.30f) * 3.8f * (diff > 0.0f ? diff : 0.0f);
                float sust  = 1.0f + (s1.p[1] - 0.5f) * 0.9f;
                float out_g = 0.7f + s1.p[3] * 0.8f;
                l = p4_fast_tanhf(l * punch * sust) * out_g;
                r = p4_fast_tanhf(r * punch * sust) * out_g;
            } else if (s1.type == 3) {
                /* 3: OTT HYPER-COMPRESSOR (upward + downward) */
                float lvl = 0.5f * (fabsf(l) + fabsf(r)) + 1e-5f;
                s_comp_env += (lvl > s_comp_env ? 0.04f : 0.004f) * (lvl - s_comp_env);
                float target = 0.25f + s1.p[1] * 0.35f;
                float g = powf(target / (s_comp_env + 0.02f), 0.55f + s1.p[0] * 0.35f);
                if (g > 3.5f) g = 3.5f;
                if (g < 0.25f) g = 0.25f;
                float wl = p4_fast_tanhf(l * g);
                float wr = p4_fast_tanhf(r * g);
                float mix = s1.p[3];
                l = l * (1.0f - mix) + wl * mix;
                r = r * (1.0f - mix) + wr * mix;
            } else if (s1.type == 4) {
                /* 4: NOISE GATE */
                float a = 0.5f * (fabsf(l) + fabsf(r));
                float thr = 0.01f + s1.p[0] * 0.35f;
                float tgt = (a >= thr) ? 1.0f : (s1.p[3] * 0.4f);
                float rel = 0.0005f + (1.0f - s1.p[2]) * 0.015f;
                s_gate_env += (tgt > s_gate_env ? 0.12f : rel) * (tgt - s_gate_env);
                l *= s_gate_env; r *= s_gate_env;
            } else if (s1.type == 5) {
                /* 5: BRICKWALL LIMITER */
                float drv = 1.0f + s1.p[0] * 3.5f;
                float ceil = 0.35f + s1.p[1] * 0.65f;
                float out_g = 0.7f + s1.p[3] * 0.6f;
                l = p4_fast_tanhf(l * drv / ceil) * ceil * out_g;
                r = p4_fast_tanhf(r * drv / ceil) * ceil * out_g;
            } else if (s1.type == 6) {
                /* 6: LO-FI PUMP COMP */
                float a = 0.5f * (fabsf(l) + fabsf(r));
                s_comp_env += (a > s_comp_env ? 0.03f : (0.0008f + s1.p[1] * 0.004f)) * (a - s_comp_env);
                float g = 1.0f / (1.0f + s_comp_env * (1.5f + s1.p[0] * 5.0f));
                float lp_c = 0.12f + (1.0f - s1.p[2]) * 0.65f;
                s_lofi_lp_l = flush_dn(s_lofi_lp_l + lp_c * (l * g * 1.8f - s_lofi_lp_l));
                s_lofi_lp_r = flush_dn(s_lofi_lp_r + lp_c * (r * g * 1.8f - s_lofi_lp_r));
                float mix = s1.p[3];
                l = l * (1.0f - mix) + s_lofi_lp_l * mix;
                r = r * (1.0f - mix) + s_lofi_lp_r * mix;
            } else {
                /* 7: STEREO WIDENER + BASS MONOIZER */
                float mid  = 0.5f * (l + r);
                float side = 0.5f * (l - r);
                s_bass_lp_s = flush_dn(s_bass_lp_s + 0.03f * (side - s_bass_lp_s));
                float side_clean = side - s_bass_lp_s * s1.p[1];
                float w = 0.4f + s1.p[0] * 2.2f;
                float out_g = 0.7f + s1.p[3] * 0.6f;
                l = (mid + side_clean * w) * out_g;
                r = (mid - side_clean * w) * out_g;
            }
        }

        /* ==================================================================
         * SLOT 3: GAIN & SATURATION (8 Synth Algorithms)
         * ================================================================== */
        if (s2.enabled) {
            float dry_l = l, dry_r = r;
            float mix = s2.p[3];
            float wl = l, wr = r;

            if (s2.type == 0) {
                /* 0: TAPE WARM */
                float drv = 1.0f + s2.p[0] * 5.0f;
                float bias = (s2.p[2] - 0.5f) * 0.28f;
                wl = p4_fast_tanhf((l + bias) * drv) - p4_fast_tanhf(bias * drv);
                wr = p4_fast_tanhf((r + bias) * drv) - p4_fast_tanhf(bias * drv);
            } else if (s2.type == 1) {
                /* 1: TUBE DIST */
                float drv = 1.5f + s2.p[0] * 9.5f;
                float cr  = 1.0f + s2.p[2] * 3.0f;
                wl = p4_fast_tanhf(p4_fast_tanhf(l * drv) * cr) * 0.85f;
                wr = p4_fast_tanhf(p4_fast_tanhf(r * drv) * cr) * 0.85f;
            } else if (s2.type == 2) {
                /* 2: SYNTH FUZZ */
                float drv  = 2.2f + s2.p[0] * 11.0f;
                float fold = 1.0f + s2.p[1] * 3.8f;
                wl = p4_fast_sin_turns(p4_fast_tanhf(l * drv) * fold * 0.38f) * 0.88f;
                wr = p4_fast_sin_turns(p4_fast_tanhf(r * drv) * fold * 0.38f) * 0.88f;
            } else if (s2.type == 3) {
                /* 3: BITCRUSH + SAMPLE-RATE DECIMATOR */
                float step_sz = 1.0f + s2.p[1] * s2.p[1] * 30.0f;
                s_bc_ph += 1.0f;
                if (s_bc_ph >= step_sz) {
                    s_bc_ph -= step_sz;
                    float levels = 2.0f + (1.0f - s2.p[0]) * 60.0f;
                    s_bc_hold_l = roundf(l * levels) / levels;
                    s_bc_hold_r = roundf(r * levels) / levels;
                }
                wl = s_bc_hold_l; wr = s_bc_hold_r;
            } else if (s2.type == 4) {
                /* 4: WEST-COAST BUCHLA WAVEFOLDER */
                float fld = 1.0f + s2.p[0] * 6.5f;
                float sym = (s2.p[1] - 0.5f) * 0.5f;
                wl = p4_fast_sin_turns((l + sym) * fld * 0.45f) * 0.88f;
                wr = p4_fast_sin_turns((r + sym) * fld * 0.45f) * 0.88f;
            } else if (s2.type == 5) {
                /* 5: ACID DIODE CLIPPER */
                float drv = 1.8f + s2.p[0] * 12.0f;
                float xl = l * drv, xr = r * drv;
                float asym = 0.25f + s2.p[1] * 0.55f;
                wl = (xl > 0.0f) ? p4_fast_tanhf(xl) : (p4_fast_tanhf(xl * (1.0f + asym)) * 0.78f);
                wr = (xr > 0.0f) ? p4_fast_tanhf(xr) : (p4_fast_tanhf(xr * (1.0f + asym)) * 0.78f);
            } else if (s2.type == 6) {
                /* 6: OCTAVE RECTIFIER FUZZ */
                float drv = 1.5f + s2.p[0] * 8.0f;
                float rl = fabsf(l * drv) * 1.4f - 0.35f;
                float rr = fabsf(r * drv) * 1.4f - 0.35f;
                wl = p4_fast_tanhf(l * drv * (1.0f - s2.p[1]) + rl * s2.p[1]);
                wr = p4_fast_tanhf(r * drv * (1.0f - s2.p[1]) + rr * s2.p[1]);
            } else {
                /* 7: MID-HUMPED SCREAMER OVERDRIVE */
                s_scr_hp_l = flush_dn(s_scr_hp_l + 0.08f * (l - s_scr_hp_l));
                s_scr_hp_r = flush_dn(s_scr_hp_r + 0.08f * (r - s_scr_hp_r));
                float mid_l = l - s_scr_hp_l * (0.4f + s2.p[1] * 0.55f);
                float mid_r = r - s_scr_hp_r * (0.4f + s2.p[1] * 0.55f);
                float drv = 1.8f + s2.p[0] * 10.0f;
                wl = p4_fast_tanhf(mid_l * drv) * 0.90f;
                wr = p4_fast_tanhf(mid_r * drv) * 0.90f;
            }

            float tone_p = (s2.type <= 1) ? s2.p[1] : s2.p[2];
            float lp_c = 0.08f + tone_p * 0.88f;
            s_gain_lp_l = flush_dn(s_gain_lp_l + lp_c * (wl - s_gain_lp_l));
            s_gain_lp_r = flush_dn(s_gain_lp_r + lp_c * (wr - s_gain_lp_r));
            l = dry_l * (1.0f - mix) + s_gain_lp_l * mix;
            r = dry_r * (1.0f - mix) + s_gain_lp_r * mix;
        }

        /* ==================================================================
         * SLOT 4: MODULATION (8 BOLD, LUSH SYNTH ALGORITHMS!)
         * ================================================================== */
        if (s3.enabled) {
            const uint32_t mmask = FX_CHORUS_MAX - 1u;
            float rate_hz = 0.15f + s3.p[0] * s3.p[0] * 12.0f;
            s_mod_lfo += rate_hz * s_inv_sr;
            if (s_mod_lfo >= 1.0f) s_mod_lfo -= 1.0f;
            s_mod_lfo2 += (rate_hz * 0.618f) * s_inv_sr;
            if (s_mod_lfo2 >= 1.0f) s_mod_lfo2 -= 1.0f;

            float lfo_l = p4_fast_sin_turns(s_mod_lfo);
            float lfo_r = p4_fast_sin_turns(s_mod_lfo + 0.25f + s3.p[2] * 0.25f);

            if (s3.type == 0) {
                /* 0: LUSH DUAL-VOICE STEREO JUNO BBD CHORUS (deep + wide!) */
                s_mod_buf_l[s_mod_idx] = l;
                s_mod_buf_r[s_mod_idx] = r;
                float depth = 60.0f + s3.p[1] * 420.0f;
                float w_off = 0.15f + s3.p[2] * 0.35f;
                float v1l = read_ring_lerp(s_mod_buf_l, mmask, s_mod_idx, 360.0f + lfo_l * depth);
                float v2l = read_ring_lerp(s_mod_buf_l, mmask, s_mod_idx, 540.0f - p4_fast_sin_turns(s_mod_lfo2) * depth * 0.8f);
                float v1r = read_ring_lerp(s_mod_buf_r, mmask, s_mod_idx, 360.0f + p4_fast_sin_turns(s_mod_lfo + w_off) * depth);
                float v2r = read_ring_lerp(s_mod_buf_r, mmask, s_mod_idx, 540.0f - p4_fast_sin_turns(s_mod_lfo2 + 0.33f) * depth * 0.8f);
                s_mod_idx = (s_mod_idx + 1u) & mmask;
                float wl = 0.65f * (v1l + v2l);
                float wr = 0.65f * (v1r + v2r);
                float mix = s3.p[3];
                l = l * (1.0f - mix * 0.45f) + wl * mix;
                r = r * (1.0f - mix * 0.45f) + wr * mix;
            } else if (s3.type == 1) {
                /* 1: DRAMATIC JET FLANGER (metallic resonant sweep!) */
                float fb = (s3.p[2] - 0.15f) * 1.05f;
                if (fb > 0.88f) fb = 0.88f;
                if (fb < -0.88f) fb = -0.88f;
                s_mod_buf_l[s_mod_idx] = p4_fast_tanhf(l + s_flg_fb_l * fb);
                s_mod_buf_r[s_mod_idx] = p4_fast_tanhf(r + s_flg_fb_r * fb);
                float dl = 14.0f + (0.5f + 0.5f * lfo_l) * (40.0f + s3.p[1] * 340.0f);
                float dr = 14.0f + (0.5f + 0.5f * lfo_r) * (40.0f + s3.p[1] * 340.0f);
                float wl = read_ring_lerp(s_mod_buf_l, mmask, s_mod_idx, dl);
                float wr = read_ring_lerp(s_mod_buf_r, mmask, s_mod_idx, dr);
                s_flg_fb_l = flush_dn(wl);
                s_flg_fb_r = flush_dn(wr);
                s_mod_idx = (s_mod_idx + 1u) & mmask;
                float mix = s3.p[3];
                l = l * (1.0f - mix * 0.4f) + wl * mix * 0.95f;
                r = r * (1.0f - mix * 0.4f) + wr * mix * 0.95f;
            } else if (s3.type == 2) {
                /* 2: DEEP 6-STAGE JARRE STEREO PHASER */
                float fb = s3.p[2] * 0.88f;
                float sw_l = 0.05f + powf(0.5f + 0.5f * lfo_l, 1.5f) * s3.p[1] * 0.88f;
                float sw_r = 0.05f + powf(0.5f + 0.5f * lfo_r, 1.5f) * s3.p[1] * 0.88f;
                float xl = l + s_ph_fb_l * fb;
                float xr = r + s_ph_fb_r * fb;
                for (int st = 0; st < 6; st++) {
                    float yl = -sw_l * xl + s_ph_l[st];
                    s_ph_l[st] = flush_dn(xl + sw_l * yl);
                    xl = yl;
                    float yr = -sw_r * xr + s_ph_r[st];
                    s_ph_r[st] = flush_dn(xr + sw_r * yr);
                    xr = yr;
                }
                s_ph_fb_l = p4_fast_tanhf(xl);
                s_ph_fb_r = p4_fast_tanhf(xr);
                float mix = s3.p[3];
                l = l * (1.0f - mix * 0.5f) + xl * mix * 0.95f;
                r = r * (1.0f - mix * 0.5f) + xr * mix * 0.95f;
            } else if (s3.type == 3) {
                /* 3: SCI-FI BIPOLAR RING MODULATOR */
                float base_hz = 25.0f + s3.p[0] * s3.p[0] * 1600.0f;
                float freq = base_hz * (1.0f + lfo_l * s3.p[1] * 0.65f);
                s_ring_ph += freq * s_inv_sr;
                if (s_ring_ph >= 1.0f) s_ring_ph -= 1.0f;
                float car_l = p4_fast_sin_turns(s_ring_ph);
                float car_r = p4_fast_sin_turns(s_ring_ph + 0.25f);
                float mix = s3.p[3];
                l = l * (1.0f - mix) + (l * car_l * 1.45f) * mix;
                r = r * (1.0f - mix) + (r * car_r * 1.45f) * mix;
            } else if (s3.type == 4) {
                /* 4: FULL 100% STEREO AUTO-PANNER */
                float depth = s3.p[1];
                float shape = s3.p[2];
                float mod = lfo_l;
                if (shape > 0.2f) mod = p4_fast_tanhf(mod * (1.0f + shape * 8.0f));
                float pan = 0.5f + 0.5f * mod; /* 0..1 */
                float gl = (1.0f - depth) + depth * (1.0f - pan) * 1.35f;
                float gr = (1.0f - depth) + depth * (pan * s3.p[3] + (1.0f - pan) * (1.0f - s3.p[3])) * 1.35f;
                l *= gl; r *= gr;
            } else if (s3.type == 5) {
                /* 5: LESLIE ROTARY SPEAKER (Doppler + Stereo AM) */
                s_mod_buf_l[s_mod_idx] = l;
                s_mod_buf_r[s_mod_idx] = r;
                float depth = 25.0f + s3.p[1] * 140.0f;
                float wl = read_ring_lerp(s_mod_buf_l, mmask, s_mod_idx, 180.0f + lfo_l * depth);
                float wr = read_ring_lerp(s_mod_buf_r, mmask, s_mod_idx, 180.0f - lfo_l * depth);
                s_mod_idx = (s_mod_idx + 1u) & mmask;
                float am_l = 0.55f + 0.45f * lfo_l;
                float am_r = 0.55f - 0.45f * lfo_l;
                float drv = 1.0f + s3.p[2] * 2.5f;
                wl = p4_fast_tanhf(wl * drv) * am_l * 1.25f;
                wr = p4_fast_tanhf(wr * drv) * am_r * 1.25f;
                float mix = s3.p[3];
                l = l * (1.0f - mix) + wl * mix;
                r = r * (1.0f - mix) + wr * mix;
            } else if (s3.type == 6) {
                /* 6: LO-FI TAPE VIBRATO (100% wet pitch warble!) */
                s_mod_buf_l[s_mod_idx] = l;
                s_mod_buf_r[s_mod_idx] = r;
                float depth = 20.0f + s3.p[1] * 260.0f;
                float drift = p4_fast_sin_turns(s_mod_lfo2) * s3.p[2] * 120.0f;
                float dl = 320.0f + lfo_l * depth + drift;
                float dr = 320.0f + lfo_r * depth - drift;
                float wl = read_ring_lerp(s_mod_buf_l, mmask, s_mod_idx, dl);
                float wr = read_ring_lerp(s_mod_buf_r, mmask, s_mod_idx, dr);
                s_mod_idx = (s_mod_idx + 1u) & mmask;
                float mix = s3.p[3];
                l = l * (1.0f - mix) + wl * mix;
                r = r * (1.0f - mix) + wr * mix;
            } else {
                /* 7: RHYTHMIC TRANCE GATE SLICER */
                float gate_w = 0.15f + s3.p[1] * 0.75f;
                float raw_g = (s_mod_lfo < gate_w) ? 1.0f : (1.0f - s3.p[3]);
                float sm_c = 0.004f + (1.0f - s3.p[2]) * 0.08f;
                s_gate_sm += sm_c * (raw_g - s_gate_sm);
                l *= s_gate_sm; r *= s_gate_sm;
            }
        }

        /* ==================================================================
         * SLOT 5: STEREO DELAY (8 Synth Algorithms in PSRAM)
         * ================================================================== */
        if (s4.enabled && s_dly_l && s_dly_r && s4.p[3] > 0.005f) {
            uint32_t tap_l = dly_samps;
            uint32_t tap_r = dly_samps;
            if (s4.type == 1) {
                s_dly_wow_ph += 0.75f * s_inv_sr;
                if (s_dly_wow_ph >= 1.0f) s_dly_wow_ph -= 1.0f;
                int32_t mod_s = (int32_t)(p4_fast_sin_turns(s_dly_wow_ph) * s4.p[2] * 48.0f);
                if ((int32_t)tap_l + mod_s > 256) tap_l = tap_r = (uint32_t)((int32_t)tap_l + mod_s);
            } else if (s4.type == 3) {
                /* Multi-Tap: golden-ratio stereo offset */
                tap_r = (uint32_t)((float)dly_samps * (0.55f + s4.p[2] * 0.42f));
            } else if (s4.type == 4) {
                /* Reverse delay: read backwards through window */
                s_dly_rev_ph += 2.0f;
                if (s_dly_rev_ph >= (float)dly_samps) s_dly_rev_ph -= (float)dly_samps;
                tap_l = tap_r = 256u + (uint32_t)s_dly_rev_ph;
            } else if (s4.type == 5) {
                /* Pitch Delay: sweeping read pointer */
                float spd = (s4.p[2] >= 0.5f) ? (1.0f + (s4.p[2] - 0.5f) * 2.0f) : (0.5f + s4.p[2]);
                s_dly_pit_r += spd;
                if (s_dly_pit_r >= (float)dly_samps) s_dly_pit_r -= (float)dly_samps;
                tap_l = tap_r = 256u + (uint32_t)s_dly_pit_r;
            }

            uint32_t ridx_l = (s_dly_idx + FX_DELAY_MAX - tap_l) % FX_DELAY_MAX;
            uint32_t ridx_r = (s_dly_idx + FX_DELAY_MAX - tap_r) % FX_DELAY_MAX;
            float dl = flush_dn(s_dly_l[ridx_l]);
            float dr = flush_dn(s_dly_r[ridx_r]);

            if (s4.type == 6) {
                /* Lo-Fi crushed delay taps */
                float lvls = 4.0f + (1.0f - s4.p[2]) * 28.0f;
                dl = roundf(dl * lvls) / lvls;
                dr = roundf(dr * lvls) / lvls;
            }

            float damp = 0.14f + (1.0f - s4.p[2]) * 0.82f;
            s_dly_lp_l = flush_dn(s_dly_lp_l + damp * (dl - s_dly_lp_l));
            s_dly_lp_r = flush_dn(s_dly_lp_r + damp * (dr - s_dly_lp_r));

            float fb = s4.p[1] * 0.86f;
            if (s4.type == 7 && s4.p[1] > 0.5f) {
                /* Freeze Delay: infinite recirculating loop! */
                s_dly_l[s_dly_idx] = p4_fast_tanhf(s_dly_lp_l * 0.992f);
                s_dly_r[s_dly_idx] = p4_fast_tanhf(s_dly_lp_r * 0.992f);
            } else if (s4.type == 0) {
                s_dly_l[s_dly_idx] = p4_fast_tanhf(l + s_dly_lp_r * fb);
                s_dly_r[s_dly_idx] = p4_fast_tanhf(r + s_dly_lp_l * fb);
            } else {
                s_dly_l[s_dly_idx] = p4_fast_tanhf(l + s_dly_lp_l * fb);
                s_dly_r[s_dly_idx] = p4_fast_tanhf(r + s_dly_lp_r * fb);
            }
            s_dly_idx = (s_dly_idx + 1u) % FX_DELAY_MAX;
            float mix = s4.p[3];
            l += s_dly_lp_l * mix;
            r += s_dly_lp_r * mix;
        }

        /* ==================================================================
         * SLOT 6: SPACE & REVERB (8 Synth Algorithms in PSRAM)
         * ================================================================== */
        if (s5.enabled && s_comb_l[0].buf && s5.p[3] > 0.005f) {
            float in_m = 0.5f * (l + r);
            float g    = 0.62f + s5.p[0] * 0.31f;
            float damp = 0.16f + s5.p[1] * 0.68f;
            float ap_g = 0.50f;
            float shim_in = 0.0f;

            if (s5.type == 1 || s5.type == 7) {
                /* 1: SHIMMER | 7: BLACKHOLE (octave-up shimmer + cosmic modulation) */
                if (s_shim_buf) {
                    s_shim_buf[s_shim_w] = in_m;
                    s_shim_w = (s_shim_w + 1u) & (FX_SHIM_MAX - 1u);
                    float spd = (s5.type == 7) ? (1.98f + 0.04f * p4_fast_sin_turns(s_rev_mod_ph)) : 2.0f;
                    s_rev_mod_ph += (0.25f + s5.p[1] * 1.5f) * s_inv_sr;
                    if (s_rev_mod_ph >= 1.0f) s_rev_mod_ph -= 1.0f;
                    s_shim_r1 += spd; if (s_shim_r1 >= (float)FX_SHIM_MAX) s_shim_r1 -= (float)FX_SHIM_MAX;
                    s_shim_r2 += spd; if (s_shim_r2 >= (float)FX_SHIM_MAX) s_shim_r2 -= (float)FX_SHIM_MAX;
                    float d1 = (float)((s_shim_w + FX_SHIM_MAX - (uint32_t)s_shim_r1) & (FX_SHIM_MAX - 1u)) / (float)FX_SHIM_MAX;
                    float w1 = 1.0f - fabsf(2.0f * d1 - 1.0f);
                    float w2 = 1.0f - w1;
                    float sh_amt = (s5.type == 7) ? (s5.p[2] * 0.75f) : (s5.p[1] * 0.75f);
                    shim_in = (s_shim_buf[(uint32_t)s_shim_r1] * w1 + s_shim_buf[(uint32_t)s_shim_r2] * w2) * sh_amt;
                }
                if (s5.type == 7) { g = 0.78f + s5.p[0] * 0.18f; damp = 0.20f; ap_g = 0.65f; }
                else              { damp = 0.20f + (1.0f - s5.p[2]) * 0.55f; }
            } else if (s5.type == 2) {
                /* 2: CLOUD */
                g = 0.74f + s5.p[0] * 0.22f; damp = 0.22f + (1.0f - s5.p[1]) * 0.50f; ap_g = 0.45f + s5.p[2] * 0.28f;
            } else if (s5.type == 3) {
                /* 3: BRIGHT PLATE */
                g = 0.60f + s5.p[0] * 0.30f; damp = 0.05f + (1.0f - s5.p[1]) * 0.35f; ap_g = 0.55f + s5.p[2] * 0.20f;
            } else if (s5.type == 4) {
                /* 4: DARK CAVE */
                g = 0.72f + s5.p[0] * 0.23f; damp = 0.50f + s5.p[1] * 0.42f;
            } else if (s5.type == 5) {
                /* 5: SPRING BOING */
                g = 0.55f + s5.p[0] * 0.32f; damp = 0.20f + (1.0f - s5.p[2]) * 0.55f; ap_g = 0.65f + s5.p[1] * 0.18f;
            } else if (s5.type == 6) {
                /* 6: 80s GATED REVERB */
                g = 0.75f + s5.p[0] * 0.18f; damp = 0.15f + (1.0f - s5.p[2]) * 0.45f;
            }

            float tank_in = in_m + shim_in;
            float rl = 0.0f, rr = 0.0f;
            for (int c = 0; c < FX_REV_COMBS; c++) {
                float yl = flush_dn(s_comb_l[c].buf[s_comb_l[c].idx]);
                s_comb_l[c].lp = flush_dn(yl * (1.0f - damp) + s_comb_l[c].lp * damp);
                s_comb_l[c].buf[s_comb_l[c].idx] = p4_fast_tanhf(tank_in + s_comb_l[c].lp * g);
                if (++s_comb_l[c].idx >= s_comb_l[c].len) s_comb_l[c].idx = 0;
                rl += yl;

                float yr = flush_dn(s_comb_r[c].buf[s_comb_r[c].idx]);
                s_comb_r[c].lp = flush_dn(yr * (1.0f - damp) + s_comb_r[c].lp * damp);
                s_comb_r[c].buf[s_comb_r[c].idx] = p4_fast_tanhf(tank_in + s_comb_r[c].lp * g);
                if (++s_comb_r[c].idx >= s_comb_r[c].len) s_comb_r[c].idx = 0;
                rr += yr;
            }
            rl *= 0.25f; rr *= 0.25f;
            for (int a = 0; a < FX_REV_APS; a++) {
                float dl = flush_dn(s_ap_l[a].buf[s_ap_l[a].idx]);
                float vl = flush_dn(rl + dl * ap_g);
                s_ap_l[a].buf[s_ap_l[a].idx] = vl;
                rl = dl - vl * ap_g;
                if (++s_ap_l[a].idx >= s_ap_l[a].len) s_ap_l[a].idx = 0;

                float dr = flush_dn(s_ap_r[a].buf[s_ap_r[a].idx]);
                float vr = flush_dn(rr + dr * ap_g);
                s_ap_r[a].buf[s_ap_r[a].idx] = vr;
                rr = dr - vr * ap_g;
                if (++s_ap_r[a].idx >= s_ap_r[a].len) s_ap_r[a].idx = 0;
            }

            if (s5.type == 6) {
                /* 80s Gated Reverb cutoff envelope */
                float a = fabsf(in_m);
                float thr = 0.04f + s5.p[1] * 0.25f;
                float tgt = (a > thr) ? 1.0f : 0.0f;
                s_rev_gate_env += (tgt > s_rev_gate_env ? 0.12f : 0.0018f) * (tgt - s_rev_gate_env);
                rl *= s_rev_gate_env * 1.4f;
                rr *= s_rev_gate_env * 1.4f;
            }

            float mix = s5.p[3];
            l += rl * mix * 0.90f;
            r += rr * mix * 0.90f;
        }

        left[i]  = p4_fast_tanhf(l);
        right[i] = p4_fast_tanhf(r);
    }
}
