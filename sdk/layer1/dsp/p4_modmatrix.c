#include "p4synth/p4_modmatrix.h"

#include <string.h>
#include <math.h>

void p4_mod_init(p4_mod_matrix_t *m)
{
    memset(m, 0, sizeof(*m));
}

void p4_mod_set_slot(p4_mod_matrix_t *m, uint8_t slot_idx,
                     p4_mod_src_t src, uint8_t dst_id, float depth)
{
    if (!m || slot_idx >= P4_MOD_MAX_SLOTS || dst_id >= P4_MOD_MAX_DESTS) return;
    if (depth < -1.0f) depth = -1.0f;
    if (depth >  1.0f) depth =  1.0f;
    m->slots[slot_idx] = (p4_mod_slot_t){
        .src = src,
        .dst_id = dst_id,
        .depth = depth,
        .enabled = (src != P4_MOD_SRC_NONE && fabsf(depth) > 1e-4f),
    };
}

void p4_mod_set_source(p4_mod_matrix_t *m, p4_mod_src_t src, float value)
{
    if (!m || src >= P4_MOD_SRC_COUNT) return;
    m->src_val[src] = value;
}

void p4_mod_process(p4_mod_matrix_t *m)
{
    if (!m) return;
    memset(m->dst_offset, 0, sizeof(m->dst_offset));
    for (int i = 0; i < P4_MOD_MAX_SLOTS; i++) {
        const p4_mod_slot_t *s = &m->slots[i];
        if (!s->enabled || s->src >= P4_MOD_SRC_COUNT || s->dst_id >= P4_MOD_MAX_DESTS) continue;
        m->dst_offset[s->dst_id] += m->src_val[s->src] * s->depth;
    }
}

float p4_mod_get_dest(const p4_mod_matrix_t *m, uint8_t dst_id, float base_val)
{
    if (!m || dst_id >= P4_MOD_MAX_DESTS) return base_val;
    float v = base_val + m->dst_offset[dst_id];
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return v;
}

/* ============================================================================
 * MPE Voice Allocator
 * ============================================================================ */
void p4_mpe_init(p4_mpe_alloc_t *a, uint8_t num_voices, float bend_range_semi)
{
    memset(a, 0, sizeof(*a));
    if (num_voices == 0 || num_voices > P4_MPE_MAX_VOICES) num_voices = P4_MPE_MAX_VOICES;
    a->num_voices = num_voices;
    a->bend_range_semi = (bend_range_semi > 0.0f) ? bend_range_semi : 48.0f;
}

int p4_mpe_handle_event(p4_mpe_alloc_t *a, const p4_event_t *ev)
{
    if (!a || !ev) return -1;

    if (ev->type == P4_EVT_NOTE_ON) {
        int slot = -1;
        uint32_t oldest = 0xFFFFFFFFu;
        for (int i = 0; i < a->num_voices; i++) {
            if (!a->voices[i].active) { slot = i; break; }
            if (!a->voices[i].gate && a->voices[i].age < oldest) {
                oldest = a->voices[i].age;
                slot = i;
            }
        }
        if (slot < 0) {
            oldest = 0xFFFFFFFFu;
            for (int i = 0; i < a->num_voices; i++) {
                if (a->voices[i].age < oldest) { oldest = a->voices[i].age; slot = i; }
            }
        }
        if (slot >= 0) {
            a->voices[slot] = (p4_mpe_voice_t){
                .active = true,
                .gate = true,
                .channel = ev->channel,
                .note = (uint8_t)ev->id,
                .velocity = ev->value,
                .pitch_bend = 0.0f,
                .slide = 0.5f,
                .pressure = ev->value,
                .age = ++a->age_counter,
            };
        }
        return slot;
    }

    if (ev->type == P4_EVT_NOTE_OFF) {
        for (int i = 0; i < a->num_voices; i++) {
            if (a->voices[i].active && a->voices[i].gate &&
                a->voices[i].note == (uint8_t)ev->id && a->voices[i].channel == ev->channel) {
                a->voices[i].gate = false;
                return i;
            }
        }
        return -1;
    }

    /* Per-channel MPE expression (Pitch Bend, CC74 Slide, Channel Pressure) */
    for (int i = 0; i < a->num_voices; i++) {
        if (!a->voices[i].active) continue;
        bool ch_match = (ev->channel == 0 || a->voices[i].channel == ev->channel);
        if (!ch_match) continue;
        if (ev->type == P4_EVT_PITCH_BEND) {
            a->voices[i].pitch_bend = ev->value;
        } else if (ev->type == P4_EVT_CC && ev->id == 74) {
            a->voices[i].slide = ev->value;
        } else if (ev->type == P4_EVT_CHANNEL_PRESSURE) {
            a->voices[i].pressure = ev->value;
        } else if (ev->type == P4_EVT_POLY_AFTERTOUCH && a->voices[i].note == (uint8_t)ev->id) {
            a->voices[i].pressure = ev->value;
        }
    }
    return -1;
}

float p4_mpe_voice_freq_hz(const p4_mpe_alloc_t *a, uint8_t voice_idx)
{
    if (!a || voice_idx >= a->num_voices) return 440.0f;
    const p4_mpe_voice_t *v = &a->voices[voice_idx];
    float semi = ((float)v->note - 69.0f) + v->pitch_bend * a->bend_range_semi;
    return 440.0f * powf(2.0f, semi / 12.0f);
}
