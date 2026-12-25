#include "p4synth/p4_timestretch.h"
#include "p4synth/p4_fastmath.h"
#include <string.h>
#include <math.h>

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float read_wrapped(const p4_timestretch_t *ts, int64_t idx)
{
    if (!ts->pcm || ts->num_frames == 0) return 0.0f;
    if (ts->loop) {
        int64_t n = (int64_t)ts->num_frames;
        idx %= n;
        if (idx < 0) idx += n;
        return ts->pcm[(uint32_t)idx];
    }
    if (idx < 0 || idx >= (int64_t)ts->num_frames) return 0.0f;
    return ts->pcm[(uint32_t)idx];
}

/* Synthesize next 512-sample WSOLA overlap-add hop with cross-correlation splice alignment */
static void wsola_synthesize_hop(p4_timestretch_t *ts)
{
    /* Shift second half of OLA buffer forward by P4_WSOLA_HOP_SYN */
    memmove(ts->ola_buf, ts->ola_buf + P4_WSOLA_HOP_SYN, P4_WSOLA_HOP_SYN * sizeof(float));
    memset(ts->ola_buf + P4_WSOLA_HOP_SYN, 0, P4_WSOLA_HOP_SYN * sizeof(float));

    int64_t natural_pos = (int64_t)ts->last_best_pos + (int64_t)P4_WSOLA_HOP_SYN;
    int64_t target_pos  = (int64_t)ts->ana_pos;

    /* Find offset delta in [-SEARCH_RAD .. +SEARCH_RAD] (stride 4 for fast Core 1 correlation)
     * that maximizes waveform similarity between natural continuation and target window. */
    int32_t best_delta = 0;
    float best_corr = -1e30f;
    const int32_t corr_len = 128;

    for (int32_t d = -P4_WSOLA_SEARCH_RAD; d <= P4_WSOLA_SEARCH_RAD; d += 4) {
        float acc = 0.0f;
        for (int32_t k = 0; k < corr_len; k += 2) {
            float ref  = read_wrapped(ts, natural_pos + k);
            float cand = read_wrapped(ts, target_pos + d + k);
            acc += ref * cand;
        }
        if (acc > best_corr) {
            best_corr = acc;
            best_delta = d;
        }
    }

    int64_t chosen = target_pos + best_delta;
    if (ts->loop && ts->num_frames > 0) {
        chosen %= (int64_t)ts->num_frames;
        if (chosen < 0) chosen += (int64_t)ts->num_frames;
    } else if (chosen < 0) {
        chosen = 0;
    }
    ts->last_best_pos = (uint32_t)chosen;

    /* Overlap-add Hann-windowed 1024-sample frame (50% Hann overlap sums to exact 1.0!) */
    const float inv_win = 1.0f / (float)P4_WSOLA_WIN_LEN;
    for (uint32_t i = 0; i < P4_WSOLA_WIN_LEN; i++) {
        float w = 0.5f * (1.0f - p4_fast_sin_turns((float)i * inv_win + 0.25f));
        ts->ola_buf[i] += read_wrapped(ts, chosen + (int64_t)i) * w;
    }

    /* Advance analysis cursor by tempo ratio (and compensate pitch resampler stride) */
    float pitch_ratio = powf(2.0f, ts->pitch_semi * (1.0f / 12.0f));
    double ana_hop = (double)P4_WSOLA_HOP_SYN * (double)ts->stretch_ratio / (double)pitch_ratio;
    ts->ana_pos += ana_hop;
    if (ts->loop && ts->num_frames > 0) {
        while (ts->ana_pos >= (double)ts->num_frames) ts->ana_pos -= (double)ts->num_frames;
        while (ts->ana_pos < 0.0) ts->ana_pos += (double)ts->num_frames;
    } else if (ts->ana_pos >= (double)ts->num_frames) {
        ts->playing = false;
    }
    ts->ola_read = 0;
}

void p4_timestretch_init(p4_timestretch_t *ts, const float *pcm, uint32_t num_frames, float sample_rate)
{
    if (!ts) return;
    memset(ts, 0, sizeof(*ts));
    ts->pcm           = pcm;
    ts->num_frames    = num_frames;
    ts->sample_rate   = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    ts->stretch_ratio = 1.0f;
    ts->pitch_semi    = 0.0f;
    ts->loop          = true;
    ts->playing       = false;
    ts->ola_read      = P4_WSOLA_HOP_SYN;
}

void p4_timestretch_set(p4_timestretch_t *ts, float stretch_ratio, float pitch_semi)
{
    if (!ts) return;
    ts->stretch_ratio = clampf(stretch_ratio, 0.5f, 2.0f);
    ts->pitch_semi    = clampf(pitch_semi, -12.0f, 12.0f);
}

void p4_timestretch_set_bpm_warp(p4_timestretch_t *ts, float src_bpm, float target_bpm)
{
    if (!ts || src_bpm < 20.0f || target_bpm < 20.0f) return;
    ts->stretch_ratio = clampf(target_bpm / src_bpm, 0.5f, 2.0f);
}

void p4_timestretch_seek(p4_timestretch_t *ts, float norm_pos, bool start_playing)
{
    if (!ts || ts->num_frames == 0) return;
    norm_pos = clampf(norm_pos, 0.0f, 0.999f);
    ts->ana_pos       = (double)norm_pos * (double)ts->num_frames;
    ts->last_best_pos = (uint32_t)ts->ana_pos;
    memset(ts->ola_buf, 0, sizeof(ts->ola_buf));
    ts->ola_read      = P4_WSOLA_HOP_SYN;
    ts->pitch_phase   = 0.0f;
    ts->prev_samp     = 0.0f;
    ts->curr_samp     = 0.0f;
    ts->playing       = start_playing;
}

float p4_timestretch_get_pos_norm(const p4_timestretch_t *ts)
{
    if (!ts || ts->num_frames == 0) return 0.0f;
    return clampf((float)(ts->ana_pos / (double)ts->num_frames), 0.0f, 1.0f);
}

static inline float pop_wsola_sample(p4_timestretch_t *ts)
{
    if (ts->ola_read >= P4_WSOLA_HOP_SYN) {
        wsola_synthesize_hop(ts);
    }
    return ts->ola_buf[ts->ola_read++];
}

void p4_timestretch_process(p4_timestretch_t *ts, float *out, uint32_t frames)
{
    if (!out) return;
    if (!ts || !ts->pcm || ts->num_frames == 0 || !ts->playing) {
        memset(out, 0, frames * sizeof(float));
        return;
    }

    float pitch_ratio = powf(2.0f, ts->pitch_semi * (1.0f / 12.0f));
    for (uint32_t n = 0; n < frames; n++) {
        if (!ts->playing) {
            out[n] = 0.0f;
            continue;
        }
        while (ts->pitch_phase >= 1.0f) {
            ts->prev_samp = ts->curr_samp;
            ts->curr_samp = pop_wsola_sample(ts);
            ts->pitch_phase -= 1.0f;
        }
        out[n] = ts->prev_samp + ts->pitch_phase * (ts->curr_samp - ts->prev_samp);
        ts->pitch_phase += pitch_ratio;
    }
}
