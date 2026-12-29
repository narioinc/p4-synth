#include "drums16_dsp.h"
#include "p4synth/p4_fastmath.h"
#include <math.h>
#include <string.h>

static const drums16_info_t k_drum_info[DRUMS16_COUNT] = {
    { "BD808", "808 SUB KICK",  36, 0.45f, 0.62f, 0.35f, 0.95f,  0.00f },
    { "BD909", "909 PUNCH BD",  37, 0.50f, 0.42f, 0.60f, 0.92f,  0.00f },
    { "SNARE", "ANALOG SNARE",  38, 0.50f, 0.45f, 0.58f, 0.88f, -0.05f },
    { "CLAP",  "808 HANDCLAP",  39, 0.50f, 0.48f, 0.55f, 0.85f,  0.08f },
    { "RIM",   "RIMSHOT",       40, 0.52f, 0.32f, 0.60f, 0.82f, -0.15f },
    { "SNAP",  "FINGER SNAP",   41, 0.55f, 0.35f, 0.65f, 0.80f,  0.18f },
    { "CHH",   "CLOSED HAT",    42, 0.50f, 0.25f, 0.65f, 0.78f, -0.22f },
    { "PEDHH", "PEDAL HAT",     43, 0.48f, 0.38f, 0.55f, 0.76f, -0.18f },
    { "OHH",   "OPEN HAT",      44, 0.50f, 0.58f, 0.68f, 0.75f, -0.22f },
    { "LTOM",  "LOW TOM",       45, 0.42f, 0.55f, 0.45f, 0.84f, -0.35f },
    { "MTOM",  "MID TOM",       46, 0.50f, 0.50f, 0.48f, 0.84f,  0.05f },
    { "HTOM",  "HIGH TOM",      47, 0.58f, 0.45f, 0.52f, 0.84f,  0.35f },
    { "COWBL", "808 COWBELL",   48, 0.50f, 0.42f, 0.55f, 0.78f,  0.25f },
    { "CLAVE", "WOOD CLAVE",    49, 0.52f, 0.30f, 0.60f, 0.78f, -0.28f },
    { "SHAKR", "SHAKER",        50, 0.55f, 0.38f, 0.70f, 0.74f,  0.30f },
    { "CRASH", "CRASH CYMBAL",  51, 0.50f, 0.65f, 0.62f, 0.72f,  0.12f },
};

static inline float clampf(float x, float lo, float hi)
{
    return (x < lo) ? lo : ((x > hi) ? hi : x);
}

static inline float fast_noise(uint32_t *rng)
{
    uint32_t x = *rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *rng = x;
    return ((float)(int32_t)(x >> 8) / 8388608.0f) - 1.0f;
}

const drums16_info_t *drums16_get_info(uint8_t id)
{
    return &k_drum_info[id < DRUMS16_COUNT ? id : 0];
}

void drums16_reset_voice_defaults(drums16_kit_t *kit, uint8_t id)
{
    if (!kit || id >= DRUMS16_COUNT) return;
    drums16_voice_t *v = &kit->voices[id];
    const drums16_info_t *info = &k_drum_info[id];
    v->tune  = info->def_tune;
    v->decay = info->def_decay;
    v->tone  = info->def_tone;
    v->level = info->def_level;
    v->pan   = info->def_pan;
}

void drums16_init(drums16_kit_t *kit, float sample_rate)
{
    if (!kit) return;
    memset(kit, 0, sizeof(*kit));
    kit->sr     = (sample_rate > 1000.0f) ? sample_rate : 48000.0f;
    kit->inv_sr = 1.0f / kit->sr;
    kit->rng    = 0x2468ACE1U;
    kit->drive  = 0.28f;
    p4_vel_init(&kit->vel_track);
    for (uint8_t i = 0; i < DRUMS16_COUNT; i++) {
        drums16_reset_voice_defaults(kit, i);
    }
}

void drums16_trigger(drums16_kit_t *kit, uint8_t id, float vel01)
{
    if (!kit || id >= DRUMS16_COUNT) return;
    drums16_voice_t *v = &kit->voices[id];
    if (v->muted) return;

    v->active     = true;
    v->phase      = 0.0f;
    v->phase2     = 0.0f;
    v->env        = 1.0f;
    v->env2       = 1.0f;
    v->pitch_env  = 1.0f;
    v->vel        = p4_vel_process(&kit->vel_track, vel01);
    v->vel_tone   = p4_vel_modulate(v->tone, kit->vel_track.last_shaped,
                                    kit->vel_track.tone_mod * kit->vel_track.depth);
    v->sample_cnt = 0;
    v->hp_z1      = 0.0f;
    v->bp_z1      = 0.0f;
    v->bp_z2      = 0.0f;
    v->lp_z1      = 0.0f;
    v->meter      = v->vel;

    /* Hi-hat choke group: Closed Hat & Pedal Hat choke Open Hat */
    if (id == DRUM16_CHH || id == DRUM16_PEDHH) {
        kit->voices[DRUM16_OHH].env *= 0.04f;
    }
}

void drums16_process_block(drums16_kit_t *kit, float *out_l, float *out_r, size_t n)
{
    if (!kit || !out_l || !out_r) return;

    const float inv_sr = kit->inv_sr;
    /* Classic Roland TR-808 6-oscillator metallic ratios */
    static const float k_hat_f[6]   = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
    static const float k_crash_f[6] = { 296.0f, 412.7f, 587.3f, 774.2f, 1021.5f, 1485.0f };

    const float drv_gain = 1.0f + kit->drive * 2.2f;

    for (size_t i = 0; i < n; i++) {
        float mix_l = 0.0f;
        float mix_r = 0.0f;

        /* Advance metallic square banks only if needed */
        float hat_metal = 0.0f;
        bool need_hat = kit->voices[DRUM16_CHH].active ||
                        kit->voices[DRUM16_PEDHH].active ||
                        kit->voices[DRUM16_OHH].active;
        if (need_hat) {
            for (int k = 0; k < 6; k++) {
                kit->hat_ph[k] += k_hat_f[k] * inv_sr;
                if (kit->hat_ph[k] >= 1.0f) kit->hat_ph[k] -= 1.0f;
                hat_metal += (kit->hat_ph[k] < 0.5f) ? 0.166f : -0.166f;
            }
        }

        float crash_metal = 0.0f;
        if (kit->voices[DRUM16_CRASH].active) {
            for (int k = 0; k < 6; k++) {
                kit->crash_ph[k] += k_crash_f[k] * inv_sr;
                if (kit->crash_ph[k] >= 1.0f) kit->crash_ph[k] -= 1.0f;
                crash_metal += (kit->crash_ph[k] < 0.5f) ? 0.166f : -0.166f;
            }
        }

        for (int d = 0; d < DRUMS16_COUNT; d++) {
            drums16_voice_t *v = &kit->voices[d];
            if (!v->active) continue;

            float s = 0.0f;
            float t_ms = (float)v->sample_cnt * (1000.0f * inv_sr);
            const float vt = v->vel_tone;

            switch (d) {
            case DRUM16_BD808: {
                /* Deep 808 Sub Kick: slow body tail + smooth pitch sweep + warm saturation */
                float base_f = 36.0f + v->tune * 32.0f;
                float freq   = base_f + (120.0f + vt * 90.0f) * v->pitch_env;
                v->phase += freq * inv_sr;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float body = p4_fast_sin_turns(v->phase);
                float click = (v->sample_cnt < 48U) ? (fast_noise(&kit->rng) * (0.15f + vt * 0.35f) * v->pitch_env) : 0.0f;
                s = p4_fast_tanhf((body + click) * (1.25f + vt * 1.4f)) * v->env;
                v->pitch_env *= 0.9962f;
                v->env       *= (0.99945f + v->decay * 0.00046f);
                break;
            }
            case DRUM16_BD909: {
                /* Punchy 909 Kick: snappy transient beater click + tight rapid pitch drop */
                float base_f = 48.0f + v->tune * 38.0f;
                float freq   = base_f + (210.0f + vt * 140.0f) * v->pitch_env;
                v->phase += freq * inv_sr;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float body = p4_fast_sin_turns(v->phase);
                float beater = (v->sample_cnt < 96U) ? (fast_noise(&kit->rng) * (0.35f + vt * 0.55f) * v->env2) : 0.0f;
                s = p4_fast_tanhf((body * 1.55f + beater) * (1.3f + vt * 0.9f)) * v->env;
                v->pitch_env *= 0.9935f;
                v->env2      *= 0.9720f;
                v->env       *= (0.99910f + v->decay * 0.00072f);
                break;
            }
            case DRUM16_SNARE: {
                /* Dual-mode membrane body (180 + 330 Hz) + bandpassed crisp snare wires */
                float f1 = (150.0f + v->tune * 95.0f) * (1.0f + 0.35f * v->pitch_env);
                float f2 = f1 * 1.78f;
                v->phase  += f1 * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
                v->phase2 += f2 * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
                float body = (p4_fast_sin_turns(v->phase) * 0.65f + p4_fast_sin_turns(v->phase2) * 0.35f) * v->env2;
                float nz = fast_noise(&kit->rng);
                float hp = nz - v->hp_z1;
                v->hp_z1 = nz * 0.82f + v->hp_z1 * 0.18f;
                float snap = hp * (0.45f + vt * 0.75f) * v->env;
                s = body * 0.72f + snap * 0.68f;
                v->pitch_env *= 0.9910f;
                v->env2      *= 0.9985f;
                v->env       *= (0.99900f + v->decay * 0.00078f);
                break;
            }
            case DRUM16_CLAP: {
                /* Classic 808 4-burst staggered bandpass handclap + reverberant tail */
                float nz = fast_noise(&kit->rng);
                /* Simple 2-pole resonant bandpass around 1.1..1.8 kHz */
                float bp_f = 0.14f + vt * 0.14f;
                float bp_q = 0.45f;
                float hp = nz - v->bp_z2 - bp_q * v->bp_z1;
                v->bp_z1 += bp_f * hp;
                v->bp_z2 += bp_f * v->bp_z1;
                float burst = 0.0f;
                if (t_ms < 10.0f)       burst = 1.0f - (t_ms / 10.0f);
                else if (t_ms < 20.0f)  burst = 0.95f * (1.0f - (t_ms - 10.0f) / 10.0f);
                else if (t_ms < 30.0f)  burst = 0.90f * (1.0f - (t_ms - 20.0f) / 10.0f);
                else                    burst = v->env;
                s = p4_fast_tanhf(v->bp_z1 * 2.2f) * burst;
                if (t_ms >= 30.0f) {
                    v->env *= (0.99890f + v->decay * 0.00088f);
                }
                break;
            }
            case DRUM16_RIM: {
                /* Resonant dual-band woodblock / rimshot click */
                float f1 = 420.0f + v->tune * 240.0f;
                float f2 = 1550.0f + vt * 750.0f;
                v->phase  += f1 * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
                v->phase2 += f2 * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
                float click = (v->sample_cnt < 32U) ? (fast_noise(&kit->rng) * 0.45f) : 0.0f;
                s = p4_fast_tanhf((p4_fast_sin_turns(v->phase) * 0.65f +
                                   p4_fast_sin_turns(v->phase2) * 0.55f + click) * 1.6f) * v->env;
                v->env *= (0.9965f + v->decay * 0.0024f);
                break;
            }
            case DRUM16_SNAP: {
                /* Crisp finger snap: pre-tick + resonant 2.2 kHz bandpass pop */
                float nz = fast_noise(&kit->rng);
                float bp_f = 0.24f + vt * 0.16f;
                float hp = nz - v->bp_z2 - 0.30f * v->bp_z1;
                v->bp_z1 += bp_f * hp;
                v->bp_z2 += bp_f * v->bp_z1;
                float gate = (t_ms < 7.0f) ? 0.35f : v->env;
                s = p4_fast_tanhf(v->bp_z1 * 2.8f) * gate;
                if (t_ms >= 7.0f) {
                    v->env *= (0.9970f + v->decay * 0.0022f);
                }
                break;
            }
            case DRUM16_CHH:
            case DRUM16_PEDHH:
            case DRUM16_OHH: {
                /* 6-oscillator metallic noise + bright HPF */
                float src = hat_metal * (0.65f + vt * 0.35f) + fast_noise(&kit->rng) * 0.28f;
                float hp = src - v->hp_z1;
                v->hp_z1 = src * 0.88f + v->hp_z1 * 0.12f;
                s = hp * v->env * 0.82f;
                if (d == DRUM16_CHH) {
                    v->env *= (0.9968f + v->decay * 0.0023f);
                } else if (d == DRUM16_PEDHH) {
                    v->env *= (0.9978f + v->decay * 0.0017f);
                } else {
                    v->env *= (0.99935f + v->decay * 0.00052f);
                }
                break;
            }
            case DRUM16_LTOM:
            case DRUM16_MTOM:
            case DRUM16_HTOM: {
                float base_f = (d == DRUM16_LTOM) ? (62.0f + v->tune * 45.0f) :
                               (d == DRUM16_MTOM) ? (100.0f + v->tune * 60.0f) :
                                                    (150.0f + v->tune * 85.0f);
                float freq = base_f * (1.0f + (0.55f + vt * 0.45f) * v->pitch_env);
                v->phase += freq * inv_sr;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float stick = (v->sample_cnt < 48U) ? (fast_noise(&kit->rng) * 0.25f * vt) : 0.0f;
                s = p4_fast_tanhf((p4_fast_sin_turns(v->phase) + stick) * (1.15f + vt * 0.5f)) * v->env;
                v->pitch_env *= 0.9955f;
                v->env       *= (0.99915f + v->decay * 0.00068f);
                break;
            }
            case DRUM16_COWBELL: {
                /* Classic 808 540 Hz + 800 Hz dual-square bandpass cowbell */
                float ratio = 0.82f + v->tune * 0.36f;
                v->phase  += 540.0f * ratio * inv_sr; if (v->phase  >= 1.0f) v->phase  -= 1.0f;
                v->phase2 += 800.0f * ratio * inv_sr; if (v->phase2 >= 1.0f) v->phase2 -= 1.0f;
                float sq = ((v->phase < 0.5f) ? 0.5f : -0.5f) + ((v->phase2 < 0.5f) ? 0.5f : -0.5f);
                float bp_f = 0.10f + vt * 0.12f;
                float hp = sq - v->bp_z2 - 0.38f * v->bp_z1;
                v->bp_z1 += bp_f * hp;
                v->bp_z2 += bp_f * v->bp_z1;
                s = p4_fast_tanhf(v->bp_z1 * 1.8f) * (v->env * 0.72f + v->env2 * 0.45f);
                v->env2 *= 0.9972f;
                v->env  *= (0.99920f + v->decay * 0.00062f);
                break;
            }
            case DRUM16_CLAVE: {
                /* Pure resonant high wooden clave ping (~2.1..2.8 kHz) */
                float f = 1950.0f + v->tune * 950.0f;
                v->phase += f * inv_sr;
                if (v->phase >= 1.0f) v->phase -= 1.0f;
                float wave = p4_fast_sin_turns(v->phase) + 0.18f * vt * p4_fast_sin_turns(v->phase * 2.0f);
                s = wave * v->env * 0.85f;
                v->env *= (0.9972f + v->decay * 0.0020f);
                break;
            }
            case DRUM16_SHAKER: {
                /* Soft attack + bright high-passed maraca/shaker noise burst */
                float nz = fast_noise(&kit->rng);
                float hp = nz - v->hp_z1;
                v->hp_z1 = nz * 0.90f + v->hp_z1 * 0.10f;
                float atk = (t_ms < 14.0f) ? (t_ms / 14.0f) : 1.0f;
                s = hp * atk * v->env * (0.55f + vt * 0.45f);
                if (t_ms >= 14.0f) {
                    v->env *= (0.9980f + v->decay * 0.0015f);
                }
                break;
            }
            case DRUM16_CRASH: {
                /* Metallic 6-oscillator + filtered noise shimmering crash/ride */
                float src = crash_metal * (0.60f + vt * 0.35f) + fast_noise(&kit->rng) * 0.40f;
                float hp = src - v->hp_z1;
                v->hp_z1 = src * 0.82f + v->hp_z1 * 0.18f;
                s = p4_fast_tanhf(hp * 1.15f) * v->env * 0.72f;
                v->env *= (0.99958f + v->decay * 0.00035f);
                break;
            }
            default:
                break;
            }

            float g = v->vel * v->level;
            float pan_r = 0.5f + 0.5f * v->pan;
            float pan_l = 1.0f - pan_r;
            mix_l += s * g * pan_l * 1.414f;
            mix_r += s * g * pan_r * 1.414f;

            v->sample_cnt++;
            if (v->env < 0.0008f && v->sample_cnt > 256U) {
                v->active = false;
                v->env = 0.0f;
            }
        }

        /* Master warm punch / soft-clipper */
        out_l[i] += p4_fast_tanhf(mix_l * drv_gain) * 0.78f;
        out_r[i] += p4_fast_tanhf(mix_r * drv_gain) * 0.78f;
    }

    /* Smooth decay of UI pad meters once per block */
    for (int d = 0; d < DRUMS16_COUNT; d++) {
        kit->voices[d].meter *= 0.90f;
        if (kit->voices[d].meter < 0.02f) kit->voices[d].meter = 0.0f;
    }
}
