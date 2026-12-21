#include "p4synth/p4_looper.h"

#include <string.h>
#include <math.h>
#include "esp_heap_caps.h"

static inline int16_t f32_to_i16(float x)
{
    if (!isfinite(x)) return 0;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    return (int16_t)(x * 32767.0f);
}

bool p4_looper_init(p4_looper_t *lp, uint32_t sample_rate, uint32_t max_seconds)
{
    if (!lp) return false;
    memset(lp, 0, sizeof(*lp));
    lp->sample_rate = sample_rate ? sample_rate : 48000u;
    if (max_seconds == 0) max_seconds = 8;
    if (max_seconds > 20) max_seconds = 20;

    uint32_t max_frames = lp->sample_rate * max_seconds;
    size_t bytes = (size_t)max_frames * 2u * sizeof(int16_t);

    for (int t = 0; t < P4_LOOPER_MAX_TRACKS; t++) {
        lp->tracks[t].buf = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        lp->tracks[t].undo_buf = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!lp->tracks[t].buf || !lp->tracks[t].undo_buf) return false;
        lp->tracks[t].max_frames = max_frames;
        lp->tracks[t].volume = 0.85f;
        lp->tracks[t].state = P4_LOOP_EMPTY;
    }
    return true;
}

void p4_looper_rec_toggle(p4_looper_t *lp, uint8_t track_idx)
{
    if (!lp || track_idx >= P4_LOOPER_MAX_TRACKS) return;
    p4_loop_track_t *tr = &lp->tracks[track_idx];

    if (tr->state == P4_LOOP_EMPTY) {
        tr->length = 0;
        tr->play_pos = 0.0f;
        tr->state = P4_LOOP_RECORDING;
    } else if (tr->state == P4_LOOP_RECORDING) {
        if (tr->length < 256) {
            tr->state = P4_LOOP_EMPTY;
        } else {
            if (lp->master_length == 0) lp->master_length = tr->length;
            tr->play_pos = 0.0f;
            tr->state = P4_LOOP_PLAYING;
        }
    } else if (tr->state == P4_LOOP_PLAYING) {
        /* Snapshot for Undo before entering overdub */
        memcpy(tr->undo_buf, tr->buf, (size_t)tr->length * 2u * sizeof(int16_t));
        tr->has_undo = true;
        tr->state = P4_LOOP_OVERDUBBING;
    } else if (tr->state == P4_LOOP_OVERDUBBING) {
        tr->state = P4_LOOP_PLAYING;
    } else if (tr->state == P4_LOOP_MUTED) {
        tr->state = P4_LOOP_PLAYING;
    }
}

void p4_looper_mute_toggle(p4_looper_t *lp, uint8_t track_idx)
{
    if (!lp || track_idx >= P4_LOOPER_MAX_TRACKS) return;
    p4_loop_track_t *tr = &lp->tracks[track_idx];
    if (tr->state == P4_LOOP_PLAYING || tr->state == P4_LOOP_OVERDUBBING) tr->state = P4_LOOP_MUTED;
    else if (tr->state == P4_LOOP_MUTED) tr->state = P4_LOOP_PLAYING;
}

void p4_looper_clear(p4_looper_t *lp, uint8_t track_idx)
{
    if (!lp || track_idx >= P4_LOOPER_MAX_TRACKS) return;
    p4_loop_track_t *tr = &lp->tracks[track_idx];
    tr->state = P4_LOOP_EMPTY;
    tr->length = 0;
    tr->play_pos = 0.0f;
    tr->has_undo = false;

    bool any = false;
    for (int t = 0; t < P4_LOOPER_MAX_TRACKS; t++) {
        if (lp->tracks[t].state != P4_LOOP_EMPTY) any = true;
    }
    if (!any) lp->master_length = 0;
}

void p4_looper_undo(p4_looper_t *lp, uint8_t track_idx)
{
    if (!lp || track_idx >= P4_LOOPER_MAX_TRACKS) return;
    p4_loop_track_t *tr = &lp->tracks[track_idx];
    if (tr->has_undo && tr->length > 0) {
        memcpy(tr->buf, tr->undo_buf, (size_t)tr->length * 2u * sizeof(int16_t));
        tr->has_undo = false;
        if (tr->state == P4_LOOP_OVERDUBBING) tr->state = P4_LOOP_PLAYING;
    }
}

void p4_looper_set_fx(p4_looper_t *lp, uint8_t track_idx,
                      bool reverse, bool half_speed, float volume)
{
    if (!lp || track_idx >= P4_LOOPER_MAX_TRACKS) return;
    p4_loop_track_t *tr = &lp->tracks[track_idx];
    tr->reverse = reverse;
    tr->half_speed = half_speed;
    tr->volume = fmaxf(0.0f, fminf(volume, 1.0f));
}

void p4_looper_process_block(p4_looper_t *lp,
                             const float *in_l, const float *in_r,
                             float *out_l, float *out_r,
                             size_t n)
{
    if (!lp || !in_l || !in_r || !out_l || !out_r) return;
    const float inv_i16 = 1.0f / 32768.0f;

    for (int t = 0; t < P4_LOOPER_MAX_TRACKS; t++) {
        p4_loop_track_t *tr = &lp->tracks[t];
        if (!tr->buf || tr->state == P4_LOOP_EMPTY) continue;

        if (tr->state == P4_LOOP_RECORDING) {
            uint32_t limit = (lp->master_length > 0 && lp->master_length <= tr->max_frames)
                             ? lp->master_length : tr->max_frames;
            for (size_t i = 0; i < n; i++) {
                if (tr->length < limit) {
                    tr->buf[tr->length * 2u]     = f32_to_i16(in_l[i]);
                    tr->buf[tr->length * 2u + 1] = f32_to_i16(in_r[i]);
                    tr->length++;
                } else {
                    if (lp->master_length == 0) lp->master_length = tr->length;
                    tr->play_pos = 0.0f;
                    tr->state = P4_LOOP_PLAYING;
                    break;
                }
            }
            continue;
        }

        if (tr->length == 0) continue;
        float step = (tr->half_speed ? 0.5f : 1.0f) * (tr->reverse ? -1.0f : 1.0f);
        float vol = tr->volume;

        for (size_t i = 0; i < n; i++) {
            uint32_t idx = (uint32_t)tr->play_pos % tr->length;
            float sl = (float)tr->buf[idx * 2u]     * inv_i16;
            float sr = (float)tr->buf[idx * 2u + 1] * inv_i16;

            if (tr->state == P4_LOOP_OVERDUBBING) {
                float nl = tanhf(sl + in_l[i]);
                float nr = tanhf(sr + in_r[i]);
                tr->buf[idx * 2u]     = f32_to_i16(nl);
                tr->buf[idx * 2u + 1] = f32_to_i16(nr);
                sl = nl;
                sr = nr;
            }

            if (tr->state != P4_LOOP_MUTED) {
                out_l[i] += sl * vol;
                out_r[i] += sr * vol;
            }

            tr->play_pos += step;
            if (tr->play_pos < 0.0f) tr->play_pos += (float)tr->length;
            if (tr->play_pos >= (float)tr->length) tr->play_pos -= (float)tr->length;
        }
    }
}
