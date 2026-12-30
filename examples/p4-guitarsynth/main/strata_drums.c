#include "strata_drums.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include "esp_attr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

static const char *k_voice_names[STRATA_DRUM_VOICES] = {
    "KICK 1", "KICK 2", "SNARE",  "SNARE2",
    "CLAP",   "RIM",    "CL HAT", "OP HAT",
    "LO TOM", "MD TOM", "HI TOM", "CRASH",
    "RIDE",   "PERC 1", "PERC 2", "SHAKER",
};

static const char *k_kit_names[STRATA_DRUM_KITS] = {
    "ANALOG", "FILTER", "PITCH", "MOD/FX", "CHIP", "AMBIENT", "INDUST",
};

typedef struct {
    float pitch_mul;
    float decay_mul;
    float drive;
    float chip_bits; /* 0 = clean analog, >0 = retro chip quantization levels */
    float tone_lp;   /* 0.15 .. 1.0 brightness */
} kit_profile_t;

static const kit_profile_t k_kits[STRATA_DRUM_KITS] = {
    /* 0: ANALOG   */ { 1.00f, 1.05f, 1.35f,  0.0f, 0.85f },
    /* 1: FILTER   */ { 1.08f, 0.85f, 1.25f,  0.0f, 0.92f },
    /* 2: PITCH    */ { 0.88f, 1.35f, 1.05f,  0.0f, 0.72f },
    /* 3: MOD/FX   */ { 1.02f, 1.00f, 1.50f,  0.0f, 0.88f },
    /* 4: CHIP     */ { 1.15f, 0.75f, 1.45f, 12.0f, 0.95f },
    /* 5: AMBIENT  */ { 0.82f, 1.40f, 0.95f,  0.0f, 0.52f },
    /* 6: INDUST   */ { 0.85f, 1.10f, 2.60f, 20.0f, 0.80f },
};

typedef struct {
    bool     active;
    float    env;
    float    p_env;
    float    phase;
    float    phase2;
    float    vel;
    float    hp_x1, hp_y1;
    float    lp_y1;
    uint32_t age;
} drum_voice_t;

static float s_sr = 48000.0f;
static strata_drums_state_t s_st;
static drum_voice_t s_v[STRATA_DRUM_VOICES];
static volatile uint32_t s_trig_mask = 0;
static float s_trig_vel[STRATA_DRUM_VOICES];
static float s_step_acc = 0.0f;
static uint32_t s_rng = 0x5A3C91E7u;

static inline float fast_tanh(float x)
{
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

static inline float white_noise(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(int32_t)s_rng * (1.0f / 2147483648.0f);
}

static void start_voice_rt(uint8_t idx, float vel)
{
    if (idx >= STRATA_DRUM_VOICES) return;
    /* Closed hat (6) chokes Open hat (7) */
    if (idx == 6) s_v[7].env *= 0.05f;
    drum_voice_t *v = &s_v[idx];
    v->active = true;
    v->env    = 1.0f;
    v->p_env  = 1.0f;
    v->phase  = 0.0f;
    v->phase2 = 0.0f;
    v->vel    = (vel < 0.1f) ? 0.1f : ((vel > 1.0f) ? 1.0f : vel);
    v->age    = 0;
}

void strata_drums_trigger(uint8_t voice, float vel)
{
    if (voice >= STRATA_DRUM_VOICES) return;
    s_trig_vel[voice] = vel;
    __sync_fetch_and_or(&s_trig_mask, (1u << voice));
}

void strata_drums_clear(void)
{
    memset(s_st.steps, 0, sizeof(s_st.steps));
}

void strata_drums_load_preset(uint8_t kit_idx)
{
    if (kit_idx >= STRATA_DRUM_KITS) kit_idx = 0;
    strata_drums_clear();

    /* Compact 16-bit step bitmasks (bit 0 = step 0 .. bit 15 = step 15) per voice */
    static const struct { uint8_t v; uint16_t mask; } k_pat[STRATA_DRUM_KITS][6] = {
        /* 0: ANALOG (Classic 808 synthwave groove) */
        { {0, 0x1111}, {2, 0x1010}, {4, 0x1000}, {6, 0x5555}, {7, 0x0404}, {13, 0x0208} },
        /* 1: FILTER (Funk breakbeat) */
        { {0, 0x0489}, {2, 0x1010}, {5, 0x0240}, {6, 0x7777}, {7, 0x0800}, {15, 0xAAAA} },
        /* 2: PITCH (Cinematic ambient half-time) */
        { {1, 0x0101}, {3, 0x0100}, {6, 0x1111}, {12, 0x4040}, {14, 0x0400}, {15, 0x5555} },
        /* 3: MOD/FX (Electro 4-on-floor + cowbell) */
        { {0, 0x1111}, {2, 0x1010}, {4, 0x1010}, {6, 0x4444}, {7, 0x2222}, {13, 0x4224} },
        /* 4: CHIP (Fast 8-bit arcade chiptune beat) */
        { {0, 0x2525}, {2, 0x1010}, {5, 0x0202}, {6, 0xFFFF}, {13, 0x0840}, {14, 0x4008} },
        /* 5: AMBIENT (Downtempo soft pulse) */
        { {1, 0x0401}, {5, 0x1010}, {6, 0x1111}, {12, 0x0010}, {14, 0x0200}, {15, 0x4444} },
        /* 6: INDUST (Heavy industrial machine stomp) */
        { {0, 0x1111}, {1, 0x0404}, {2, 0x1010}, {4, 0x4040}, {6, 0x5555}, {13, 0x2080} },
    };

    for (int i = 0; i < 6; i++) {
        uint8_t v = k_pat[kit_idx][i].v;
        uint16_t m = k_pat[kit_idx][i].mask;
        for (int s = 0; s < STRATA_DRUM_STEPS; s++) {
            if (m & (1u << s)) s_st.steps[v][s] = 1;
        }
    }
}

void strata_drums_select_kit(uint8_t kit_idx, bool load_preset_pattern)
{
    if (kit_idx >= STRATA_DRUM_KITS) kit_idx = 0;
    s_st.kit = kit_idx;
    if (load_preset_pattern) {
        strata_drums_load_preset(kit_idx);
    }
}

void strata_drums_init(float sample_rate)
{
    s_sr = sample_rate > 1000.0f ? sample_rate : 48000.0f;
    memset(&s_st, 0, sizeof(s_st));
    memset(s_v, 0, sizeof(s_v));
    s_st.playing  = false;
    s_st.bpm      = 112.0f;
    s_st.volume   = 0.65f;
    s_st.swing    = 0.08f;
    s_st.kit      = 0;
    s_st.sync_kit = true;
    s_st.cur_step = 0;
    s_step_acc    = 0.0f;
    strata_drums_load_preset(0);
}

strata_drums_state_t *strata_drums_state(void) { return &s_st; }
const char *strata_drums_voice_name(uint8_t voice) { return k_voice_names[voice & 15u]; }
const char *strata_drums_kit_name(uint8_t kit_idx) { return k_kit_names[kit_idx < STRATA_DRUM_KITS ? kit_idx : 0]; }

static float IRAM_ATTR render_voice_sample(uint8_t idx, drum_voice_t *v, const kit_profile_t *kp,
                                           float inv_sr, float inv_dm)
{
    float out = 0.0f;
    float pm = kp->pitch_mul;
    float nz = white_noise();

    switch (idx) {
    case 0: /* KICK 1 (Punchy 808/909 kick) */
    case 1: /* KICK 2 (Deep sub boom kick) */ {
        float base = (idx == 0) ? 48.0f : 38.0f;
        float sweep = (idx == 0) ? 145.0f : 95.0f;
        float hz = (base + sweep * v->p_env) * pm;
        v->phase += hz * inv_sr;
        if (v->phase >= 1.0f) v->phase -= 1.0f;
        float body = (kp->chip_bits > 0.0f)
            ? ((v->phase < 0.5f) ? (1.0f - 4.0f * fabsf(v->phase - 0.25f)) : -(1.0f - 4.0f * fabsf(v->phase - 0.75f)))
            : p4_fast_sin_turns(v->phase);
        float click = (v->age < 120) ? (nz * 0.25f * (1.0f - (float)v->age * (1.0f / 120.0f))) : 0.0f;
        out = (body * 0.92f + click) * v->env;
        v->p_env *= 0.9962f;
        v->env   *= (idx == 0) ? (1.0f - 0.00018f * inv_dm) : (1.0f - 0.00011f * inv_dm);
        break;
    }
    case 2: /* SNARE */
    case 3: /* SNARE 2 (Tight) */ {
        float hz = ((idx == 2 ? 175.0f : 230.0f) + 90.0f * v->p_env) * pm;
        v->phase += hz * inv_sr;
        if (v->phase >= 1.0f) v->phase -= 1.0f;
        float hp = 0.78f * (v->hp_y1 + nz - v->hp_x1);
        v->hp_x1 = nz; v->hp_y1 = hp;
        float body = p4_fast_sin_turns(v->phase) * v->p_env;
        out = (body * 0.55f + hp * 0.65f) * v->env;
        v->p_env *= 0.9945f;
        v->env   *= (idx == 2) ? (1.0f - 0.00028f * inv_dm) : (1.0f - 0.00042f * inv_dm);
        break;
    }
    case 4: /* CLAP (3-tap burst) */ {
        float hp = 0.84f * (v->hp_y1 + nz - v->hp_x1);
        v->hp_x1 = nz; v->hp_y1 = hp;
        float burst = 1.0f;
        if (v->age < 1400) {
            uint32_t m = v->age % 460;
            burst = (m < 260) ? 1.0f : 0.25f;
        }
        out = hp * burst * v->env * 0.90f;
        v->env *= (1.0f - 0.00026f * inv_dm);
        break;
    }
    case 5: /* RIM */ {
        float hz = 780.0f * pm;
        v->phase += hz * inv_sr;
        if (v->phase >= 1.0f) v->phase -= 1.0f;
        out = (p4_fast_sin_turns(v->phase) * 0.7f + nz * 0.35f) * v->env;
        v->env *= (1.0f - 0.0014f * inv_dm);
        break;
    }
    case 6: /* CLOSED HAT */
    case 7: /* OPEN HAT */ {
        float hp = 0.92f * (v->hp_y1 + nz - v->hp_x1);
        v->hp_x1 = nz; v->hp_y1 = hp;
        v->phase  += (3120.0f * pm) * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
        v->phase2 += (4780.0f * pm) * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
        float met = ((v->phase < 0.5f) ? 0.35f : -0.35f) * ((v->phase2 < 0.5f) ? 1.0f : -1.0f);
        out = (hp * 0.55f + met * 0.45f) * v->env * 0.65f;
        v->env *= (idx == 6) ? (1.0f - 0.0011f * inv_dm) : (1.0f - 0.00018f * inv_dm);
        break;
    }
    case 8:  /* LO TOM */
    case 9:  /* MD TOM */
    case 10: /* HI TOM */ {
        float base = (idx == 8) ? 72.0f : ((idx == 9) ? 112.0f : 165.0f);
        float hz = (base + base * 0.8f * v->p_env) * pm;
        v->phase += hz * inv_sr; if (v->phase >= 1.0f) v->phase -= 1.0f;
        out = p4_fast_sin_turns(v->phase) * v->env * 0.85f;
        v->p_env *= 0.9965f;
        v->env   *= (1.0f - 0.00022f * inv_dm);
        break;
    }
    case 11: /* CRASH */
    case 12: /* RIDE */ {
        float hp = 0.90f * (v->hp_y1 + nz - v->hp_x1);
        v->hp_x1 = nz; v->hp_y1 = hp;
        float f1 = (idx == 11) ? 2640.0f : 3420.0f;
        float f2 = (idx == 11) ? 3910.0f : 5180.0f;
        v->phase  += (f1 * pm) * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
        v->phase2 += (f2 * pm) * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
        float bell = p4_fast_sin_turns(v->phase) * p4_fast_sin_turns(v->phase2);
        out = (hp * (idx == 11 ? 0.55f : 0.25f) + bell * (idx == 11 ? 0.45f : 0.75f)) * v->env * 0.65f;
        v->env *= (idx == 11) ? (1.0f - 0.00009f * inv_dm) : (1.0f - 0.00016f * inv_dm);
        break;
    }
    case 13: /* PERC 1 (Cowbell / Metallic FM) */ {
        v->phase  += (540.0f * pm) * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
        v->phase2 += (800.0f * pm) * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
        float s1 = (v->phase  < 0.5f) ? 0.5f : -0.5f;
        float s2 = (v->phase2 < 0.5f) ? 0.5f : -0.5f;
        out = (s1 + s2) * 0.55f * v->env;
        v->env *= (1.0f - 0.00042f * inv_dm);
        break;
    }
    case 14: /* PERC 2 (Conga / Blip) */ {
        float hz = (260.0f + 220.0f * v->p_env) * pm;
        v->phase += hz * inv_sr; if (v->phase >= 1.0f) v->phase -= 1.0f;
        out = p4_fast_sin_turns(v->phase) * v->env * 0.78f;
        v->p_env *= 0.993f;
        v->env   *= (1.0f - 0.00045f * inv_dm);
        break;
    }
    case 15: /* SHAKER */ {
        float hp = 0.88f * (v->hp_y1 + nz - v->hp_x1);
        v->hp_x1 = nz; v->hp_y1 = hp;
        out = hp * v->env * 0.45f;
        v->env *= (1.0f - 0.00085f * inv_dm);
        break;
    }
    }

    v->age++;
    if (kp->chip_bits > 0.0f) {
        out = (float)(int32_t)(out * kp->chip_bits) * (1.0f / kp->chip_bits);
    }
    v->lp_y1 += kp->tone_lp * (out - v->lp_y1);
    if (v->env < 0.0005f) {
        v->active = false;
        v->env = 0.0f;
    }
    return fast_tanh(v->lp_y1 * kp->drive) * v->vel;
}

void IRAM_ATTR strata_drums_render_add(float *out_l, float *out_r, size_t nframes)
{
    if (!out_l || !out_r || nframes == 0) return;

    /* Consume any Core 0 manual pad auditions */
    uint32_t mask = __sync_fetch_and_and(&s_trig_mask, 0u);
    if (mask) {
        for (uint8_t i = 0; i < STRATA_DRUM_VOICES; i++) {
            if (mask & (1u << i)) start_voice_rt(i, s_trig_vel[i]);
        }
    }

    /* Fast-path: 0% CPU when sequencer is stopped and all 16 voices are silent */
    if (!s_st.playing) {
        bool any = false;
        for (uint8_t v = 0; v < STRATA_DRUM_VOICES; v++) {
            if (s_v[v].active) { any = true; break; }
        }
        if (!any) {
            s_step_acc = 0.0f;
            return;
        }
    }

    const kit_profile_t *kp = &k_kits[s_st.kit < STRATA_DRUM_KITS ? s_st.kit : 0];
    const float bpm = (s_st.bpm < 60.0f) ? 60.0f : ((s_st.bpm > 180.0f) ? 180.0f : s_st.bpm);
    const float base_step_samples = (s_sr * 15.0f) / bpm; /* 16th note in samples */
    const float vol = s_st.volume * 0.58f;
    const float inv_sr = 1.0f / s_sr;
    const float inv_dm = 1.0f / kp->decay_mul;

    /* Subtle stereo pan table across the 16 voices */
    static const float k_pan[STRATA_DRUM_VOICES] = {
        0.50f, 0.50f, 0.48f, 0.54f, 0.52f, 0.35f, 0.68f, 0.72f,
        0.30f, 0.50f, 0.70f, 0.25f, 0.76f, 0.62f, 0.38f, 0.65f,
    };

    for (size_t i = 0; i < nframes; i++) {
        if (s_st.playing) {
            float swing_mul = (s_st.cur_step & 1u) ? (1.0f - s_st.swing * 0.5f) : (1.0f + s_st.swing * 0.5f);
            float step_len = base_step_samples * swing_mul;
            if (s_step_acc <= 0.0f) {
                uint8_t st = s_st.cur_step;
                for (uint8_t v = 0; v < STRATA_DRUM_VOICES; v++) {
                    if (s_st.steps[v][st]) start_voice_rt(v, 0.92f);
                }
            }
            s_step_acc += 1.0f;
            if (s_step_acc >= step_len) {
                s_step_acc -= step_len;
                s_st.cur_step = (uint8_t)((s_st.cur_step + 1u) & 15u);
                uint8_t st = s_st.cur_step;
                for (uint8_t v = 0; v < STRATA_DRUM_VOICES; v++) {
                    if (s_st.steps[v][st]) start_voice_rt(v, 0.92f);
                }
            }
        } else {
            s_step_acc = 0.0f;
        }

        float dl = 0.0f, dr = 0.0f;
        for (uint8_t v = 0; v < STRATA_DRUM_VOICES; v++) {
            if (!s_v[v].active) continue;
            float s = render_voice_sample(v, &s_v[v], kp, inv_sr, inv_dm);
            dl += s * (1.0f - k_pan[v] * 0.55f);
            dr += s * (0.45f + k_pan[v] * 0.55f);
        }
        out_l[i] += dl * vol;
        out_r[i] += dr * vol;
    }
}
