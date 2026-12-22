#include "p4synth/p4_drums.h"

#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline float next_noise(uint32_t *rng)
{
    *rng = (*rng) * 1664525u + 1013904223u;
    return (float)((int32_t)(*rng)) * (1.0f / 2147483648.0f);
}

void p4_drums_init(p4_drum_kit_t *dk, float sample_rate)
{
    if (!dk) return;
    memset(dk, 0, sizeof(*dk));
    dk->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    dk->rng = 0x12345678u;
    for (int i = 0; i < P4_DRUM_COUNT; i++) {
        dk->voices[i].tune  = 0.5f;
        dk->voices[i].decay = 0.5f;
        dk->voices[i].tone  = 0.5f;
    }
}

void p4_drums_set_params(p4_drum_kit_t *dk, p4_drum_id_t id, float tune, float decay, float tone)
{
    if (!dk || id >= P4_DRUM_COUNT) return;
    dk->voices[id].tune  = fmaxf(0.0f, fminf(tune, 1.0f));
    dk->voices[id].decay = fmaxf(0.0f, fminf(decay, 1.0f));
    dk->voices[id].tone  = fmaxf(0.0f, fminf(tone, 1.0f));
}

void p4_drums_trigger(p4_drum_kit_t *dk, p4_drum_id_t id, float vel01)
{
    if (!dk || id >= P4_DRUM_COUNT) return;
    p4_drum_voice_t *v = &dk->voices[id];
    v->active = true;
    v->phase = 0.0f;
    v->phase2 = 0.0f;
    v->env = 1.0f;
    v->pitch_env = 1.0f;
    v->vel = fmaxf(0.05f, fminf(vel01, 1.0f));
    v->sample_cnt = 0;
    if (id == P4_DRUM_CHH) {
        dk->voices[P4_DRUM_OHH].active = false; /* Authentic hi-hat choke */
    }
}

bool p4_drums_trigger_midi(p4_drum_kit_t *dk, uint8_t midi_note, float vel01)
{
    switch (midi_note) {
        case 36: p4_drums_trigger(dk, P4_DRUM_KICK, vel01);    return true;
        case 37: p4_drums_trigger(dk, P4_DRUM_RIM, vel01);     return true;
        case 38: case 40: p4_drums_trigger(dk, P4_DRUM_SNARE, vel01); return true;
        case 39: p4_drums_trigger(dk, P4_DRUM_CLAP, vel01);    return true;
        case 42: case 44: p4_drums_trigger(dk, P4_DRUM_CHH, vel01);   return true;
        case 45: case 47: p4_drums_trigger(dk, P4_DRUM_TOM, vel01);   return true;
        case 46: p4_drums_trigger(dk, P4_DRUM_OHH, vel01);     return true;
        case 56: case 49: p4_drums_trigger(dk, P4_DRUM_COWBELL, vel01); return true;
        default: return false;
    }
}

void p4_drums_process_block(p4_drum_kit_t *dk, float *out_l, float *out_r, size_t n)
{
    if (!dk || !out_l || !out_r) return;
    static const float hat_freqs[6] = { 205.3f, 304.4f, 369.6f, 522.7f, 540.0f, 800.0f };
    const float inv_sr = 1.0f / dk->sr;

    for (size_t i = 0; i < n; i++) {
        float mix_l = 0.0f, mix_r = 0.0f;
        float nz = next_noise(&dk->rng);

        /* Shared 808 6-oscillator metallic square bank for CHH/OHH */
        float metal = 0.0f;
        if (dk->voices[P4_DRUM_CHH].active || dk->voices[P4_DRUM_OHH].active) {
            for (int h = 0; h < 6; h++) {
                dk->hat_ph[h] += hat_freqs[h] * inv_sr;
                if (dk->hat_ph[h] >= 1.0f) dk->hat_ph[h] -= 1.0f;
                metal += (dk->hat_ph[h] < 0.5f) ? 0.16f : -0.16f;
            }
        }

        /* 1. KICK: Exponential pitch drop 180->48 Hz + punchy sub body */
        p4_drum_voice_t *k = &dk->voices[P4_DRUM_KICK];
        if (k->active) {
            float f_base = 38.0f + k->tune * 32.0f;
            float freq = f_base + 165.0f * k->pitch_env;
            k->phase += 2.0f * (float)M_PI * freq * inv_sr;
            if (k->phase > 2.0f * (float)M_PI) k->phase -= 2.0f * (float)M_PI;
            float s = tanhf(sinf(k->phase) * (1.2f + k->tone * 1.4f)) * k->env * k->vel * 0.72f;
            mix_l += s; mix_r += s;
            k->pitch_env *= 0.9945f;
            k->env *= (0.99945f + k->decay * 0.00045f);
            if (k->env < 0.0005f) k->active = false;
        }

        /* 2. SNARE: 185 Hz body + high-passed snappy noise */
        p4_drum_voice_t *sn = &dk->voices[P4_DRUM_SNARE];
        if (sn->active) {
            float f = (150.0f + sn->tune * 90.0f) * (1.0f + 0.45f * sn->pitch_env);
            sn->phase += 2.0f * (float)M_PI * f * inv_sr;
            float body = sinf(sn->phase) * sn->pitch_env;
            sn->hp_z1 += 0.35f * (nz - sn->hp_z1);
            float snap = (nz - sn->hp_z1) * (0.4f + sn->tone * 0.8f);
            float s = (body * 0.55f + snap * 0.65f) * sn->env * sn->vel * 0.58f;
            mix_l += s; mix_r += s;
            sn->pitch_env *= 0.9970f;
            sn->env *= (0.9986f + sn->decay * 0.0010f);
            if (sn->env < 0.0005f) sn->active = false;
        }

        /* 3. CLAP: 3 staggered 10 ms micro-bursts + resonant tail */
        p4_drum_voice_t *cl = &dk->voices[P4_DRUM_CLAP];
        if (cl->active) {
            uint32_t c = cl->sample_cnt++;
            float burst = (c < 1440u) ? ((c % 480u) < 260u ? 1.0f : 0.15f) : cl->env;
            cl->bp_z1 += 0.28f * (nz - cl->bp_z1);
            cl->bp_z2 += 0.10f * (cl->bp_z1 - cl->bp_z2);
            float s = (cl->bp_z1 - cl->bp_z2) * 2.2f * burst * cl->vel * 0.50f;
            mix_l += s * 0.95f; mix_r += s * 1.05f;
            if (c >= 1440u) cl->env *= (0.9988f + cl->decay * 0.0009f);
            if (cl->env < 0.0008f) cl->active = false;
        }

        /* 4 & 5. CLOSED & OPEN HI-HATS (stereo panned slightly right) */
        for (int hid = P4_DRUM_CHH; hid <= P4_DRUM_OHH; hid++) {
            p4_drum_voice_t *hh = &dk->voices[hid];
            if (!hh->active) continue;
            float raw = metal * 0.75f + nz * 0.35f;
            hh->hp_z1 += 0.55f * (raw - hh->hp_z1);
            float s = (raw - hh->hp_z1) * hh->env * hh->vel * 0.42f;
            mix_l += s * 0.85f; mix_r += s * 1.15f;
            float dec = (hid == P4_DRUM_CHH) ? (0.9962f + hh->decay * 0.0022f)
                                              : (0.99935f + hh->decay * 0.0005f);
            hh->env *= dec;
            if (hh->env < 0.0008f) hh->active = false;
        }

        /* 6. TOM (panned slightly left) */
        p4_drum_voice_t *tm = &dk->voices[P4_DRUM_TOM];
        if (tm->active) {
            float f = (85.0f + tm->tune * 110.0f) * (1.0f + 0.65f * tm->pitch_env);
            tm->phase += 2.0f * (float)M_PI * f * inv_sr;
            float s = sinf(tm->phase) * tm->env * tm->vel * 0.55f;
            mix_l += s * 1.15f; mix_r += s * 0.85f;
            tm->pitch_env *= 0.9972f;
            tm->env *= (0.9992f + tm->decay * 0.0006f);
            if (tm->env < 0.0005f) tm->active = false;
        }

        /* 7. RIMSHOT */
        p4_drum_voice_t *rm = &dk->voices[P4_DRUM_RIM];
        if (rm->active) {
            rm->phase += 2.0f * (float)M_PI * (460.0f + rm->tune * 220.0f) * inv_sr;
            rm->phase2 += 2.0f * (float)M_PI * 1680.0f * inv_sr;
            float s = (sinf(rm->phase) * 0.6f + sinf(rm->phase2) * 0.4f) * rm->env * rm->vel * 0.52f;
            mix_l += s; mix_r += s;
            rm->env *= 0.9910f;
            if (rm->env < 0.001f) rm->active = false;
        }

        /* 8. 808 COWBELL (540 Hz + 800 Hz square waves) */
        p4_drum_voice_t *cb = &dk->voices[P4_DRUM_COWBELL];
        if (cb->active) {
            cb->phase += 540.0f * (0.85f + cb->tune * 0.3f) * inv_sr;
            cb->phase2 += 800.0f * (0.85f + cb->tune * 0.3f) * inv_sr;
            if (cb->phase >= 1.0f) cb->phase -= 1.0f;
            if (cb->phase2 >= 1.0f) cb->phase2 -= 1.0f;
            float sq = ((cb->phase < 0.5f) ? 0.5f : -0.5f) + ((cb->phase2 < 0.5f) ? 0.5f : -0.5f);
            cb->bp_z1 += 0.18f * (sq - cb->bp_z1);
            float s = cb->bp_z1 * cb->env * cb->vel * 0.45f;
            mix_l += s * 1.1f; mix_r += s * 0.9f;
            cb->env *= (0.9991f + cb->decay * 0.0006f);
            if (cb->env < 0.0006f) cb->active = false;
        }

        out_l[i] += mix_l;
        out_r[i] += mix_r;
    }
}
