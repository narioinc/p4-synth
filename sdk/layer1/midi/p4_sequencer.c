#include "p4synth/p4_sequencer.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_audio.h"

#include <string.h>
#include <math.h>

void p4_seq_init(p4_sequencer_t *seq, float bpm, p4_seq_note_cb_t note_cb, void *ctx)
{
    if (!seq) return;
    memset(seq, 0, sizeof(*seq));
    seq->bpm = (bpm >= 40.0f && bpm <= 240.0f) ? bpm : 120.0f;
    seq->rng = 0xCAFEBABEu;
    seq->note_cb = note_cb;
    seq->note_ctx = ctx;
    for (int t = 0; t < P4_SEQ_MAX_TRACKS; t++) {
        seq->tracks[t].length = 16;
        seq->tracks[t].channel = (uint8_t)t;
    }
}

void p4_seq_set_running(p4_sequencer_t *seq, bool running)
{
    if (!seq) return;
    if (running && !seq->running) {
        seq->last_step_us = 0;
        seq->global_step = 0;
        for (int t = 0; t < P4_SEQ_MAX_TRACKS; t++) seq->tracks[t].cur_step = 0;
    }
    seq->running = running;
}

void p4_seq_set_tempo(p4_sequencer_t *seq, float bpm, float swing)
{
    if (!seq) return;
    seq->bpm = fmaxf(40.0f, fminf(bpm, 240.0f));
    seq->swing = fmaxf(0.0f, fminf(swing, 0.40f));
}

void p4_seq_config_track(p4_sequencer_t *seq, uint8_t track, uint8_t length, uint8_t channel)
{
    if (!seq || track >= P4_SEQ_MAX_TRACKS) return;
    if (length < 1) length = 1;
    if (length > P4_SEQ_MAX_STEPS) length = P4_SEQ_MAX_STEPS;
    seq->tracks[track].length = length;
    seq->tracks[track].channel = channel & 0x0F;
}

void p4_seq_set_step(p4_sequencer_t *seq, uint8_t track, uint8_t step,
                     bool active, uint8_t note, uint8_t vel, uint8_t prob_pct, uint8_t ratchet)
{
    if (!seq || track >= P4_SEQ_MAX_TRACKS || step >= P4_SEQ_MAX_STEPS) return;
    p4_seq_step_t *st = &seq->tracks[track].steps[step];
    st->active = active;
    st->note = note & 0x7F;
    st->velocity = (vel > 127) ? 127 : (vel == 0 ? 100 : vel);
    st->gate_pct = 75;
    st->prob_pct = (prob_pct > 100) ? 100 : prob_pct;
    st->ratchet = (ratchet < 1) ? 1 : (ratchet > 4 ? 4 : ratchet);
}

void p4_seq_set_plock(p4_sequencer_t *seq, uint8_t track, uint8_t step,
                      uint8_t slot, uint16_t ctrl_id, float value)
{
    if (!seq || track >= P4_SEQ_MAX_TRACKS || step >= P4_SEQ_MAX_STEPS || slot >= P4_SEQ_MAX_PLOCKS) return;
    seq->tracks[track].steps[step].plocks[slot] = (p4_seq_plock_t){
        .enabled = true,
        .ctrl_id = ctrl_id,
        .value = fmaxf(0.0f, fminf(value, 1.0f)),
    };
}

void p4_seq_euclidean(p4_sequencer_t *seq, uint8_t track, uint8_t pulses, uint8_t steps,
                      uint8_t rotation, uint8_t note, uint8_t vel)
{
    if (!seq || track >= P4_SEQ_MAX_TRACKS) return;
    if (steps < 1) steps = 1;
    if (steps > P4_SEQ_MAX_STEPS) steps = P4_SEQ_MAX_STEPS;
    if (pulses > steps) pulses = steps;
    seq->tracks[track].length = steps;

    /* Bresenham / Bjorklund evenly-distributed Euclidean pulse generator */
    for (uint8_t i = 0; i < steps; i++) {
        uint8_t dst = (uint8_t)((i + rotation) % steps);
        bool hit = (((uint16_t)i * (uint16_t)pulses) % (uint16_t)steps) < (uint16_t)pulses;
        p4_seq_set_step(seq, track, dst, hit, note, vel, 100, 1);
    }
}

static void emit_step_note(p4_sequencer_t *seq, uint8_t tr, bool on, uint8_t ch, uint8_t note, float vel)
{
    if (seq->note_cb) {
        seq->note_cb(tr, on, ch, note, vel, seq->note_ctx);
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

void p4_seq_tick(p4_sequencer_t *seq, uint64_t now_us)
{
    if (!seq || !seq->running) return;

    /* Base 16th-note step duration = 60,000,000 / (bpm * 4) microseconds */
    float base_us = 15000000.0f / seq->bpm;
    bool odd = (seq->global_step & 1u) != 0;
    uint64_t step_us = (uint64_t)(base_us * (odd ? (1.0f - seq->swing) : (1.0f + seq->swing)));

    if (seq->last_step_us == 0) {
        seq->last_step_us = now_us;
    } else if ((now_us - seq->last_step_us) < step_us) {
        return;
    } else {
        seq->last_step_us += step_us;
        if ((now_us - seq->last_step_us) > step_us * 3) seq->last_step_us = now_us;
    }

    for (uint8_t t = 0; t < P4_SEQ_MAX_TRACKS; t++) {
        p4_seq_track_t *tr = &seq->tracks[t];
        uint8_t st_idx = tr->cur_step % tr->length;
        tr->cur_step = (uint8_t)((st_idx + 1u) % tr->length);
        if (tr->muted) continue;

        const p4_seq_step_t *st = &tr->steps[st_idx];
        if (!st->active) continue;

        if (st->prob_pct < 100) {
            seq->rng = seq->rng * 1664525u + 1013904223u;
            if (((seq->rng >> 16) % 100u) >= st->prob_pct) continue;
        }

        /* Apply Elektron-style Parameter Locks before triggering note */
        for (int p = 0; p < P4_SEQ_MAX_PLOCKS; p++) {
            if (st->plocks[p].enabled) {
                p4_ctrl_set_value(st->plocks[p].ctrl_id, st->plocks[p].value, P4_CTRL_SRC_INTERNAL);
            }
        }
        emit_step_note(seq, t, true, tr->channel, st->note, (float)st->velocity / 127.0f);
    }

    seq->global_step++;
}
