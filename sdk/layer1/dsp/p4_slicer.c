#include "p4synth/p4_slicer.h"
#include "p4synth/p4_sample_edit.h"
#include "p4synth/p4_fastmath.h"
#include <string.h>
#include <math.h>

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

void p4_slicer_init(p4_slicer_t *s, const float *pcm, uint32_t num_frames, float sample_rate)
{
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->pcm         = pcm;
    s->num_frames  = num_frames;
    s->sample_rate = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    s->fade_frames = (uint32_t)(s->sample_rate * 0.002f); /* 2 ms click-free edge ramp */
    if (s->fade_frames < 16U) s->fade_frames = 16U;
}

static void init_slice_defaults(p4_slice_t *sl, uint32_t start, uint32_t end, uint8_t choke_grp)
{
    sl->start       = start;
    sl->end         = end;
    sl->pitch_semi  = 0.0f;
    sl->gain        = 1.0f;
    sl->pan         = 0.0f;
    sl->choke_group = choke_grp;
    sl->reverse     = false;
    sl->one_shot    = true;
}

uint8_t p4_slicer_slice_grid(p4_slicer_t *s, uint8_t num_slices, uint8_t choke_grp)
{
    if (!s || !s->pcm || s->num_frames < 64) return 0;
    if (num_slices < 1) num_slices = 1;
    if (num_slices > P4_SLICER_MAX_SLICES) num_slices = P4_SLICER_MAX_SLICES;

    p4_slicer_stop_all(s);
    uint32_t boundaries[P4_SLICER_MAX_SLICES + 1];
    boundaries[0] = 0;
    for (uint8_t i = 1; i < num_slices; i++) {
        uint32_t raw = (uint32_t)(((uint64_t)s->num_frames * i) / num_slices);
        boundaries[i] = p4_sample_find_zero_crossing(s->pcm, s->num_frames, raw, 128);
    }
    boundaries[num_slices] = s->num_frames;

    s->num_slices = num_slices;
    for (uint8_t i = 0; i < num_slices; i++) {
        uint32_t a = boundaries[i];
        uint32_t b = boundaries[i + 1];
        if (b <= a + 16U) b = (a + 16U < s->num_frames) ? (a + 16U) : s->num_frames;
        init_slice_defaults(&s->slices[i], a, b, choke_grp);
    }
    return s->num_slices;
}

uint8_t p4_slicer_slice_transients(p4_slicer_t *s, float sensitivity, float min_gap_ms,
                                   uint8_t max_slices, uint8_t choke_grp)
{
    if (!s || !s->pcm || s->num_frames < 512) return 0;
    sensitivity = clampf(sensitivity, 0.0f, 1.0f);
    if (max_slices < 1) max_slices = 1;
    if (max_slices > P4_SLICER_MAX_SLICES) max_slices = P4_SLICER_MAX_SLICES;
    if (min_gap_ms < 20.0f) min_gap_ms = 20.0f;

    p4_slicer_stop_all(s);

    const uint32_t hop = 128;
    const uint32_t min_gap_frames = (uint32_t)(min_gap_ms * 0.001f * s->sample_rate);
    /* Higher sensitivity lowers the onset jump threshold */
    const float ratio_thresh = 3.2f - sensitivity * 2.0f; /* 3.2 down to 1.2 */
    const float floor_thresh = 0.015f * (1.2f - sensitivity * 0.85f);

    uint32_t starts[P4_SLICER_MAX_SLICES];
    uint8_t count = 0;
    starts[count++] = 0;

    float slow_env = 0.0f;
    float prev_e = 0.0f;
    uint32_t last_hit = 0;

    for (uint32_t pos = hop; pos + hop < s->num_frames && count < max_slices; pos += hop) {
        float e = 0.0f;
        float hf = 0.0f;
        for (uint32_t k = 0; k < hop; k++) {
            float x = s->pcm[pos + k];
            float d = x - s->pcm[pos + k - 1U];
            e  += x * x;
            hf += d * d;
        }
        float fast = sqrtf((e + 0.65f * hf) / (float)hop);
        float flux = fast - prev_e;
        prev_e = fast;

        if (slow_env < 1e-4f) slow_env = fast;
        if (flux > floor_thresh &&
            fast > slow_env * ratio_thresh &&
            (pos - last_hit) >= min_gap_frames) {
            uint32_t snapped = p4_sample_find_zero_crossing(s->pcm, s->num_frames, pos, 96);
            if (snapped > starts[count - 1U] + 64U) {
                starts[count++] = snapped;
                last_hit = snapped;
            }
        }
        slow_env = 0.88f * slow_env + 0.12f * fast;
    }

    s->num_slices = count;
    for (uint8_t i = 0; i < count; i++) {
        uint32_t a = starts[i];
        uint32_t b = (i + 1U < count) ? starts[i + 1U] : s->num_frames;
        init_slice_defaults(&s->slices[i], a, b, choke_grp);
    }
    return s->num_slices;
}

void p4_slicer_trigger(p4_slicer_t *s, uint8_t slice_idx, float velocity)
{
    if (!s || !s->pcm || slice_idx >= s->num_slices) return;
    const p4_slice_t *sl = &s->slices[slice_idx];
    if (sl->end <= sl->start + 4U) return;

    /* Choke any active voices in the same choke group (smooth fast release) */
    if (sl->choke_group != 0) {
        for (int i = 0; i < P4_SLICER_MAX_VOICES; i++) {
            if (s->voices[i].active && s->voices[i].choke_group == sl->choke_group) {
                s->voices[i].releasing = true;
            }
        }
    }

    int slot = -1;
    uint32_t oldest = 0xFFFFFFFFU;
    for (int i = 0; i < P4_SLICER_MAX_VOICES; i++) {
        if (!s->voices[i].active) { slot = i; break; }
        if (s->voices[i].age < oldest) { oldest = s->voices[i].age; slot = i; }
    }
    if (slot < 0) return;

    double rate = pow(2.0, (double)clampf(sl->pitch_semi, -24.0f, 24.0f) / 12.0);
    float pan01 = 0.5f * (clampf(sl->pan, -1.0f, 1.0f) + 1.0f);

    p4_slice_voice_t *v = &s->voices[slot];
    v->active      = true;
    v->slice_idx   = slice_idx;
    v->choke_group = sl->choke_group;
    v->pos         = sl->reverse ? (double)(sl->end - 1U) : (double)sl->start;
    v->inc         = sl->reverse ? -rate : rate;
    v->env         = 0.0f;
    v->vel         = clampf(velocity, 0.05f, 1.0f) * sl->gain;
    v->pan_l       = p4_fast_sin_turns(0.25f * (1.0f - pan01)) * 1.41421356f;
    v->pan_r       = p4_fast_sin_turns(0.25f * pan01) * 1.41421356f;
    v->releasing   = false;
    v->age         = ++s->age_counter;
}

void p4_slicer_release(p4_slicer_t *s, uint8_t slice_idx)
{
    if (!s || slice_idx >= s->num_slices) return;
    if (s->slices[slice_idx].one_shot) return;
    for (int i = 0; i < P4_SLICER_MAX_VOICES; i++) {
        if (s->voices[i].active && s->voices[i].slice_idx == slice_idx) {
            s->voices[i].releasing = true;
        }
    }
}

void p4_slicer_stop_all(p4_slicer_t *s)
{
    if (!s) return;
    memset(s->voices, 0, sizeof(s->voices));
}

void p4_slicer_render_add(p4_slicer_t *s, float *out_l, float *out_r, uint32_t frames)
{
    if (!s || !s->pcm || !out_l || !out_r) return;
    const float fade_inc = 1.0f / (float)s->fade_frames;
    const float choke_dec = 1.0f / (float)(s->fade_frames > 32U ? s->fade_frames : 32U);

    for (int i = 0; i < P4_SLICER_MAX_VOICES; i++) {
        p4_slice_voice_t *v = &s->voices[i];
        if (!v->active) continue;
        const p4_slice_t *sl = &s->slices[v->slice_idx];

        for (uint32_t n = 0; n < frames; n++) {
            if (v->pos < (double)sl->start || v->pos >= (double)(sl->end - 1U)) {
                v->active = false;
                break;
            }
            uint32_t idx = (uint32_t)v->pos;
            float frac = (float)(v->pos - (double)idx);
            float samp = s->pcm[idx] + frac * (s->pcm[idx + 1U] - s->pcm[idx]);

            /* Click-free attack/release + slice-end micro-fade */
            if (!v->releasing) {
                v->env += fade_inc;
                if (v->env > 1.0f) v->env = 1.0f;
            } else {
                v->env -= choke_dec;
                if (v->env <= 0.0005f) {
                    v->active = false;
                    break;
                }
            }

            float edge_g = 1.0f;
            double rem = (v->inc > 0.0) ? ((double)sl->end - v->pos) : (v->pos - (double)sl->start);
            if (rem < (double)s->fade_frames) {
                edge_g = (float)rem * fade_inc;
                if (edge_g < 0.0f) edge_g = 0.0f;
            }

            float w = samp * v->env * edge_g * v->vel;
            out_l[n] += w * v->pan_l;
            out_r[n] += w * v->pan_r;
            v->pos += v->inc;
        }
    }
}
