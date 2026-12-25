#include "p4synth/p4_mpe.h"
#include <string.h>
#include <math.h>

void p4_mpe_init(p4_mpe_t *mpe, float member_pb_semitones)
{
    if (!mpe) return;
    memset(mpe, 0, sizeof(*mpe));
    mpe->master_ch       = 0;  /* MIDI Ch 1 */
    mpe->member_lo       = 1;  /* MIDI Ch 2 */
    mpe->member_hi       = 15; /* MIDI Ch 16 */
    mpe->member_pb_range = (member_pb_semitones > 0.0f) ? member_pb_semitones : 48.0f;
    mpe->master_pb_range = 2.0f;
    mpe->master_slide    = 0.5f;
}

void p4_mpe_configure_zone(p4_mpe_t *mpe, bool upper_zone, uint8_t member_count,
                           float member_pb_semi, float master_pb_semi)
{
    if (!mpe) return;
    if (member_count < 1) member_count = 1;
    if (member_count > 15) member_count = 15;
    if (upper_zone) {
        mpe->master_ch = 15;
        mpe->member_hi = 14;
        mpe->member_lo = (uint8_t)(15 - member_count);
    } else {
        mpe->master_ch = 0;
        mpe->member_lo = 1;
        mpe->member_hi = member_count;
    }
    if (member_pb_semi > 0.0f) mpe->member_pb_range = member_pb_semi;
    if (master_pb_semi > 0.0f) mpe->master_pb_range = master_pb_semi;
}

void p4_mpe_set_callback(p4_mpe_t *mpe, p4_mpe_cb_t cb, void *user_ctx)
{
    if (!mpe) return;
    mpe->cb = cb;
    mpe->cb_ctx = user_ctx;
}

static int find_voice_by_ch(const p4_mpe_t *mpe, uint8_t ch)
{
    for (int i = 0; i < P4_MPE_MAX_VOICES; i++) {
        if (mpe->voices[i].active && mpe->voices[i].channel == ch) return i;
    }
    return -1;
}

static int alloc_voice(p4_mpe_t *mpe, uint8_t ch)
{
    /* Reuse same member channel if still active */
    int existing = find_voice_by_ch(mpe, ch);
    if (existing >= 0) return existing;

    int oldest_idx = 0;
    uint32_t oldest_age = 0xFFFFFFFFU;
    for (int i = 0; i < P4_MPE_MAX_VOICES; i++) {
        if (!mpe->voices[i].active) return i;
        if (mpe->voices[i].age < oldest_age) {
            oldest_age = mpe->voices[i].age;
            oldest_idx = i;
        }
    }
    return oldest_idx;
}

void p4_mpe_process_midi(p4_mpe_t *mpe, uint8_t status, uint8_t d1, uint8_t d2)
{
    if (!mpe) return;
    uint8_t msg = status & 0xF0U;
    uint8_t ch  = status & 0x0FU;

    /* Master channel global expression */
    if (ch == mpe->master_ch) {
        if (msg == 0xE0U) {
            int16_t raw = (int16_t)(((uint16_t)d2 << 7) | (uint16_t)d1) - 8192;
            mpe->master_pb_semi = ((float)raw * (1.0f / 8192.0f)) * mpe->master_pb_range;
        } else if (msg == 0xB0U && d1 == 74) {
            mpe->master_slide = (float)d2 * (1.0f / 127.0f);
        } else if (msg == 0xB0U && d1 == 64) {
            mpe->sustain_pedal = (d2 >= 64);
        } else if (msg == 0xD0U) {
            mpe->master_pressure = (float)d1 * (1.0f / 127.0f);
        }
        return;
    }

    if (ch < mpe->member_lo || ch > mpe->member_hi) return;

    if (msg == 0x90U && d2 > 0) {
        int vi = alloc_voice(mpe, ch);
        p4_mpe_voice_t *v = &mpe->voices[vi];
        v->active          = true;
        v->channel         = ch;
        v->note            = d1 & 0x7FU;
        v->velocity        = (float)d2 * (1.0f / 127.0f);
        v->release_vel     = 0.0f;
        v->pitch_bend_semi = 0.0f;
        v->slide           = mpe->master_slide;
        v->pressure        = 0.0f;
        v->age             = ++mpe->age_counter;
        if (mpe->cb) mpe->cb(P4_MPE_EVT_NOTE_ON, (uint8_t)vi, v, mpe->cb_ctx);
    } else if (msg == 0x80U || (msg == 0x90U && d2 == 0)) {
        int vi = find_voice_by_ch(mpe, ch);
        if (vi >= 0) {
            p4_mpe_voice_t *v = &mpe->voices[vi];
            v->active      = false;
            v->release_vel = (float)d2 * (1.0f / 127.0f);
            if (mpe->cb) mpe->cb(P4_MPE_EVT_NOTE_OFF, (uint8_t)vi, v, mpe->cb_ctx);
        }
    } else if (msg == 0xE0U) {
        int vi = find_voice_by_ch(mpe, ch);
        if (vi >= 0) {
            int16_t raw = (int16_t)(((uint16_t)d2 << 7) | (uint16_t)d1) - 8192;
            mpe->voices[vi].pitch_bend_semi = ((float)raw * (1.0f / 8192.0f)) * mpe->member_pb_range;
            if (mpe->cb) mpe->cb(P4_MPE_EVT_EXPRESSION, (uint8_t)vi, &mpe->voices[vi], mpe->cb_ctx);
        }
    } else if (msg == 0xB0U && d1 == 74) {
        int vi = find_voice_by_ch(mpe, ch);
        if (vi >= 0) {
            mpe->voices[vi].slide = (float)d2 * (1.0f / 127.0f);
            if (mpe->cb) mpe->cb(P4_MPE_EVT_EXPRESSION, (uint8_t)vi, &mpe->voices[vi], mpe->cb_ctx);
        }
    } else if (msg == 0xD0U) {
        int vi = find_voice_by_ch(mpe, ch);
        if (vi >= 0) {
            mpe->voices[vi].pressure = (float)d1 * (1.0f / 127.0f);
            if (mpe->cb) mpe->cb(P4_MPE_EVT_EXPRESSION, (uint8_t)vi, &mpe->voices[vi], mpe->cb_ctx);
        }
    }
}

float p4_mpe_voice_freq_hz(const p4_mpe_t *mpe, uint8_t voice_idx)
{
    if (!mpe || voice_idx >= P4_MPE_MAX_VOICES) return 440.0f;
    const p4_mpe_voice_t *v = &mpe->voices[voice_idx];
    float semi = (float)v->note + v->pitch_bend_semi + mpe->master_pb_semi - 69.0f;
    return 440.0f * powf(2.0f, semi * (1.0f / 12.0f));
}
