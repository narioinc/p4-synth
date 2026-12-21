#include "p4synth/p4_midi_perf.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"

#include <string.h>

/* 12-bit pitch-class masks (bit 0 = root, bit 1 = minor 2nd, ..., bit 11 = major 7th) */
static const uint16_t k_scale_masks[P4_SCALE_COUNT] = {
    0x0FFF, /* Chromatic */
    0x0AB5, /* Major:      0,2,4,5,7,9,11 */
    0x05AD, /* Minor:      0,2,3,5,7,8,10 */
    0x06AD, /* Dorian:     0,2,3,5,7,9,10 */
    0x05AB, /* Phrygian:   0,1,3,5,7,8,10 */
    0x0295, /* Pent Major: 0,2,4,7,9 */
    0x04A9, /* Pent Minor: 0,3,5,7,10 */
    0x04E9, /* Blues:      0,3,5,6,7,10 */
};

static const int8_t k_chord_intervals[P4_CHORD_COUNT][4] = {
    { 0, -1, -1, -1 }, /* OFF */
    { 0,  7, -1, -1 }, /* POWER5 */
    { 0,  4,  7, -1 }, /* MAJOR */
    { 0,  3,  7, -1 }, /* MINOR */
    { 0,  4,  7, 11 }, /* MAJ7 */
    { 0,  3,  7, 10 }, /* MIN7 */
    { 0,  2,  7, -1 }, /* SUS2 */
    { 0,  5,  7, -1 }, /* SUS4 */
};

static void emit_note(p4_midi_perf_t *p, bool on, uint8_t ch, uint8_t note, float vel)
{
    if (note > 127) return;
    if (p->note_cb) {
        p->note_cb(on, ch, note, vel, p->note_ctx);
    } else {
        p4_event_t ev = {
            .type = on ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
            .channel = ch,
            .id = note,
            .value = vel,
        };
        p4_audio_post_event(&ev);
    }
}

void p4_perf_init(p4_midi_perf_t *p, float bpm, p4_perf_note_out_cb_t note_cb, void *ctx)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    p->bpm = (bpm >= 40.0f && bpm <= 240.0f) ? bpm : 120.0f;
    p->arp_octaves = 1;
    p->arp_dir = 1;
    p->last_arp_note = -1;
    p->note_cb = note_cb;
    p->note_ctx = ctx;
    p->rng = 0xA5A55A5Au;
}

uint8_t p4_perf_quantize_note(const p4_midi_perf_t *p, uint8_t midi_note)
{
    if (!p || p->scale == P4_SCALE_CHROMATIC || p->scale >= P4_SCALE_COUNT) return midi_note;
    uint16_t mask = k_scale_masks[p->scale];
    int pc = ((int)midi_note - (int)p->root_note) % 12;
    if (pc < 0) pc += 12;
    if (mask & (1u << pc)) return midi_note;

    /* Snap to nearest lower scale degree */
    for (int d = 1; d <= 6; d++) {
        int dn = (pc - d + 12) % 12;
        if (mask & (1u << dn)) {
            int res = (int)midi_note - d;
            return (uint8_t)(res < 0 ? 0 : res);
        }
        int up = (pc + d) % 12;
        if (mask & (1u << up)) {
            int res = (int)midi_note + d;
            return (uint8_t)(res > 127 ? 127 : res);
        }
    }
    return midi_note;
}

void p4_perf_set_scale(p4_midi_perf_t *p, p4_scale_type_t scale, uint8_t root_note)
{
    if (!p) return;
    p->scale = (scale < P4_SCALE_COUNT) ? scale : P4_SCALE_CHROMATIC;
    p->root_note = root_note % 12u;
}

void p4_perf_set_chord(p4_midi_perf_t *p, p4_chord_type_t chord)
{
    if (!p) return;
    p->chord = (chord < P4_CHORD_COUNT) ? chord : P4_CHORD_OFF;
}

void p4_perf_set_arp(p4_midi_perf_t *p, p4_arp_mode_t mode, bool latch, uint8_t octaves)
{
    if (!p) return;
    if (mode == P4_ARP_OFF && p->last_arp_note >= 0) {
        emit_note(p, false, 0, (uint8_t)p->last_arp_note, 0.0f);
        p->last_arp_note = -1;
    }
    p->arp_mode = mode;
    p->latch = latch;
    p->arp_octaves = (octaves >= 1 && octaves <= 3) ? octaves : 1;
    if (!latch && p->physical_down == 0) {
        p->held_count = 0;
    }
}

void p4_perf_set_bpm(p4_midi_perf_t *p, float bpm, bool send_usb_clock)
{
    if (!p) return;
    if (bpm < 40.0f) bpm = 40.0f;
    if (bpm > 240.0f) bpm = 240.0f;
    p->bpm = bpm;
    p->send_midi_clock = send_usb_clock;
}

static void add_held_sorted(p4_midi_perf_t *p, uint8_t note)
{
    for (uint8_t i = 0; i < p->held_count; i++) {
        if (p->held_notes[i] == note) return;
    }
    if (p->held_count >= P4_PERF_MAX_HELD) return;
    uint8_t idx = p->held_count++;
    while (idx > 0 && p->held_notes[idx - 1] > note) {
        p->held_notes[idx] = p->held_notes[idx - 1];
        idx--;
    }
    p->held_notes[idx] = note;
}

static void remove_held(p4_midi_perf_t *p, uint8_t note)
{
    for (uint8_t i = 0; i < p->held_count; i++) {
        if (p->held_notes[i] == note) {
            for (uint8_t j = i; j + 1 < p->held_count; j++) {
                p->held_notes[j] = p->held_notes[j + 1];
            }
            p->held_count--;
            return;
        }
    }
}

void p4_perf_handle_note(p4_midi_perf_t *p, bool note_on, uint8_t ch, uint8_t note, float vel)
{
    if (!p) return;
    uint8_t qnote = p4_perf_quantize_note(p, note);

    if (p->arp_mode != P4_ARP_OFF) {
        if (note_on) {
            if (p->latch && p->physical_down == 0) {
                /* Starting a fresh latched chord */
                p->held_count = 0;
            }
            p->physical_down++;
            for (int k = 0; k < 4; k++) {
                int8_t iv = k_chord_intervals[p->chord][k];
                if (iv < 0) break;
                int cn = (int)qnote + iv;
                if (cn <= 127) add_held_sorted(p, (uint8_t)cn);
            }
        } else {
            if (p->physical_down > 0) p->physical_down--;
            if (!p->latch) {
                for (int k = 0; k < 4; k++) {
                    int8_t iv = k_chord_intervals[p->chord][k];
                    if (iv < 0) break;
                    int cn = (int)qnote + iv;
                    if (cn <= 127) remove_held(p, (uint8_t)cn);
                }
            }
        }
        return;
    }

    /* Non-arp mode: direct Scale + Chord output */
    for (int k = 0; k < 4; k++) {
        int8_t iv = k_chord_intervals[p->chord][k];
        if (iv < 0) break;
        int cn = (int)qnote + iv;
        if (cn <= 127) emit_note(p, note_on, ch, (uint8_t)cn, vel);
    }
}

void p4_perf_record_ctrl(p4_midi_perf_t *p, uint16_t ctrl_id, float value)
{
    if (!p || !p->auto_rec) return;
    int slot = -1;
    for (int i = 0; i < P4_AUTO_MAX_LANES; i++) {
        if (p->lanes[i].active && p->lanes[i].ctrl_id == ctrl_id) { slot = i; break; }
        if (!p->lanes[i].active && slot < 0) slot = i;
    }
    if (slot < 0) return;
    p->lanes[slot].active = true;
    p->lanes[slot].ctrl_id = ctrl_id;
    uint32_t st = p->step_index % P4_AUTO_STEPS;
    p->lanes[slot].values[st] = value;
    p->lanes[slot].written[st] = true;
}

void p4_perf_auto_clear(p4_midi_perf_t *p)
{
    if (!p) return;
    memset(p->lanes, 0, sizeof(p->lanes));
}

void p4_perf_tick(p4_midi_perf_t *p, uint64_t now_us)
{
    if (!p) return;
    /* 24 PPQN tick period = 60,000,000 / (bpm * 24) microseconds */
    uint64_t tick_us = (uint64_t)(2500000.0f / p->bpm);
    if (p->last_tick_us == 0) {
        p->last_tick_us = now_us;
        return;
    }
    if ((now_us - p->last_tick_us) < tick_us) return;
    p->last_tick_us += tick_us;
    if ((now_us - p->last_tick_us) > tick_us * 4) p->last_tick_us = now_us;

    if (p->send_midi_clock) {
        p4_usb_midi_send_realtime(0xF8);
    }

    /* Every 6 PPQN ticks = one 16th-note step */
    if ((p->ppqn_count++ % 6u) == 0u) {
        uint32_t st = p->step_index;
        p->step_index = (p->step_index + 1u) % P4_AUTO_STEPS;

        /* 1. Playback Parameter Automation lanes */
        if (p->auto_play) {
            for (int i = 0; i < P4_AUTO_MAX_LANES; i++) {
                if (p->lanes[i].active && p->lanes[i].written[st]) {
                    p4_ctrl_set_value(p->lanes[i].ctrl_id, p->lanes[i].values[st], P4_CTRL_SRC_HARDWARE);
                }
            }
        }

        /* 2. Step Arpeggiator */
        if (p->arp_mode != P4_ARP_OFF) {
            if (p->last_arp_note >= 0) {
                emit_note(p, false, 0, (uint8_t)p->last_arp_note, 0.0f);
                p->last_arp_note = -1;
            }
            if (p->held_count > 0) {
                uint8_t total = (uint8_t)(p->held_count * p->arp_octaves);
                if (p->arp_mode == P4_ARP_RANDOM) {
                    p->rng = p->rng * 1664525u + 1013904223u;
                    p->arp_idx = (int8_t)((p->rng >> 16) % total);
                } else if (p->arp_mode == P4_ARP_DOWN) {
                    if (--p->arp_idx < 0) p->arp_idx = (int8_t)(total - 1);
                } else if (p->arp_mode == P4_ARP_UPDOWN) {
                    p->arp_idx += p->arp_dir;
                    if (p->arp_idx >= (int8_t)total) { p->arp_idx = (int8_t)(total > 1 ? total - 2 : 0); p->arp_dir = -1; }
                    else if (p->arp_idx < 0) { p->arp_idx = (int8_t)(total > 1 ? 1 : 0); p->arp_dir = 1; }
                } else {
                    if (++p->arp_idx >= (int8_t)total) p->arp_idx = 0;
                }
                uint8_t ni = (uint8_t)(p->arp_idx % p->held_count);
                uint8_t oc = (uint8_t)(p->arp_idx / p->held_count);
                int note = (int)p->held_notes[ni] + (int)oc * 12;
                if (note <= 127) {
                    emit_note(p, true, 0, (uint8_t)note, 0.85f);
                    p->last_arp_note = (int16_t)note;
                }
            }
        }
    }
}
