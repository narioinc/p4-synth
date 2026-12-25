#include "p4synth/p4_sample_edit.h"
#include "p4synth/p4_fastmath.h"
#include <math.h>
#include <string.h>

uint32_t p4_sample_find_zero_crossing(const float *pcm, uint32_t num_frames,
                                      uint32_t pos, uint32_t max_radius)
{
    if (!pcm || num_frames < 2) return 0;
    if (pos >= num_frames) pos = num_frames - 1U;
    if (max_radius == 0) return pos;

    for (uint32_t d = 0; d <= max_radius; d++) {
        if (pos + d + 1U < num_frames) {
            float a = pcm[pos + d];
            float b = pcm[pos + d + 1U];
            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f)) {
                return pos + d;
            }
        }
        if (d > 0 && pos >= d && pos - d + 1U < num_frames) {
            float a = pcm[pos - d];
            float b = pcm[pos - d + 1U];
            if ((a <= 0.0f && b >= 0.0f) || (a >= 0.0f && b <= 0.0f)) {
                return pos - d;
            }
        }
    }
    return pos;
}

void p4_sample_remove_dc(float *pcm, uint32_t num_frames)
{
    if (!pcm || num_frames == 0) return;
    double sum = 0.0;
    for (uint32_t i = 0; i < num_frames; i++) {
        sum += (double)pcm[i];
    }
    float mean = (float)(sum / (double)num_frames);
    for (uint32_t i = 0; i < num_frames; i++) {
        pcm[i] -= mean;
    }
}

float p4_sample_normalize_peak(float *pcm, uint32_t num_frames, float target_peak)
{
    if (!pcm || num_frames == 0 || target_peak <= 0.0f) return 1.0f;
    float pk = 0.0f;
    for (uint32_t i = 0; i < num_frames; i++) {
        float a = fabsf(pcm[i]);
        if (a > pk) pk = a;
    }
    if (pk < 1e-6f) return 1.0f;
    float g = target_peak / pk;
    for (uint32_t i = 0; i < num_frames; i++) {
        pcm[i] *= g;
    }
    return g;
}

void p4_sample_find_trim_bounds(const float *pcm, uint32_t num_frames, float threshold_lin,
                                uint32_t *out_start, uint32_t *out_end)
{
    uint32_t s = 0;
    uint32_t e = num_frames;
    if (pcm && num_frames > 0) {
        while (s < num_frames && fabsf(pcm[s]) < threshold_lin) s++;
        while (e > s && fabsf(pcm[e - 1U]) < threshold_lin) e--;
        if (e <= s) { s = 0; e = num_frames; }
    }
    if (out_start) *out_start = s;
    if (out_end)   *out_end   = e;
}

void p4_sample_reverse(float *pcm, uint32_t num_frames)
{
    if (!pcm || num_frames < 2) return;
    uint32_t lo = 0, hi = num_frames - 1U;
    while (lo < hi) {
        float t = pcm[lo];
        pcm[lo] = pcm[hi];
        pcm[hi] = t;
        lo++;
        hi--;
    }
}

void p4_sample_fade_in(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve)
{
    if (!pcm || num_frames == 0 || fade_frames == 0) return;
    if (fade_frames > num_frames) fade_frames = num_frames;
    float inv = 1.0f / (float)fade_frames;
    for (uint32_t i = 0; i < fade_frames; i++) {
        float t = (float)i * inv;
        pcm[i] *= exp_curve ? (t * t) : t;
    }
}

void p4_sample_fade_out(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve)
{
    if (!pcm || num_frames == 0 || fade_frames == 0) return;
    if (fade_frames > num_frames) fade_frames = num_frames;
    float inv = 1.0f / (float)fade_frames;
    uint32_t start = num_frames - fade_frames;
    for (uint32_t i = 0; i < fade_frames; i++) {
        float t = 1.0f - (float)i * inv;
        pcm[start + i] *= exp_curve ? (t * t) : t;
    }
}

void p4_sample_crossfade_loop(float *pcm, uint32_t num_frames,
                              uint32_t loop_start, uint32_t loop_end,
                              uint32_t xfade_frames)
{
    if (!pcm || loop_end > num_frames || loop_end <= loop_start + 16U || xfade_frames == 0) return;
    uint32_t max_xf = loop_start;
    uint32_t half_loop = (loop_end - loop_start) / 2U;
    if (max_xf > half_loop) max_xf = half_loop;
    if (xfade_frames > max_xf) xfade_frames = max_xf;
    if (xfade_frames == 0) return;

    float inv = 1.0f / (float)xfade_frames;
    for (uint32_t i = 0; i < xfade_frames; i++) {
        float t = (float)i * inv; /* 0 -> 1 across tail */
        float g_tail = p4_fast_sin_turns(0.25f * (1.0f - t));
        float g_pre  = p4_fast_sin_turns(0.25f * t);
        uint32_t tail_idx = loop_end - xfade_frames + i;
        uint32_t pre_idx  = loop_start - xfade_frames + i;
        pcm[tail_idx] = pcm[tail_idx] * g_tail + pcm[pre_idx] * g_pre;
    }
}

uint32_t p4_sample_resample(const float *src, uint32_t src_frames, uint32_t src_sr,
                            float *dst, uint32_t max_dst_frames, uint32_t dst_sr)
{
    if (!src || !dst || src_frames < 4 || src_sr == 0 || dst_sr == 0 || max_dst_frames == 0) return 0;
    uint32_t out_n = (uint32_t)(((uint64_t)src_frames * (uint64_t)dst_sr) / (uint64_t)src_sr);
    if (out_n > max_dst_frames) out_n = max_dst_frames;
    double step = (double)src_sr / (double)dst_sr;

    for (uint32_t i = 0; i < out_n; i++) {
        double p = (double)i * step;
        uint32_t idx = (uint32_t)p;
        if (idx + 2U >= src_frames) idx = src_frames - 3U;
        uint32_t i0 = (idx > 0) ? (idx - 1U) : 0U;
        float t = (float)(p - (double)idx);
        float y0 = src[i0], y1 = src[idx], y2 = src[idx + 1U], y3 = src[idx + 2U];
        float c0 = y1;
        float c1 = 0.5f * (y2 - y0);
        float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        dst[i] = ((c3 * t + c2) * t + c1) * t + c0;
    }
    return out_n;
}
