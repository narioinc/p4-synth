#include "p4synth/p4_wav_peaks.h"
#include "p4synth/p4_display.h"
#include <string.h>
#include <math.h>

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

void p4_wav_peaks_build(p4_wav_peaks_t *pk, const float *pcm, uint32_t num_frames)
{
    if (!pk) return;
    memset(pk, 0, sizeof(*pk));
    if (!pcm || num_frames == 0) return;

    pk->src_frames = num_frames;
    for (uint32_t b = 0; b < P4_WAV_PEAKS_BINS; b++) {
        uint32_t i0 = (uint32_t)(((uint64_t)b * num_frames) / P4_WAV_PEAKS_BINS);
        uint32_t i1 = (uint32_t)(((uint64_t)(b + 1U) * num_frames) / P4_WAV_PEAKS_BINS);
        if (i1 <= i0) i1 = (i0 + 1U <= num_frames) ? (i0 + 1U) : num_frames;

        float lo = 0.0f, hi = 0.0f;
        uint32_t stride = (i1 - i0 > 256U) ? ((i1 - i0) / 128U) : 1U;
        for (uint32_t i = i0; i < i1; i += stride) {
            float v = pcm[i];
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        if (lo < -1.0f) lo = -1.0f;
        if (hi >  1.0f) hi =  1.0f;
        pk->min_v[b] = (int8_t)(lo * 127.0f);
        pk->max_v[b] = (int8_t)(hi * 127.0f);
    }
    pk->valid = true;
}

void p4_wav_peaks_draw(const p4_wav_peaks_t *pk, p4_ui_rect_t rect,
                       float view_start, float view_end,
                       float playhead_norm,
                       const uint32_t *slice_starts, uint8_t num_slices,
                       int active_slice, uint16_t wave_col)
{
    if (rect.w < 16 || rect.h < 16) return;
    uint16_t bg   = p4_rgb565(12, 16, 26);
    uint16_t mid  = p4_rgb565(34, 46, 66);
    uint16_t brd  = p4_rgb565(64, 84, 118);
    uint16_t hi_bg = p4_rgb565(24, 42, 68);
    int cy = rect.y + rect.h / 2;

    p4_gfx_fill_rect(rect.x, rect.y, rect.w, rect.h, bg);
    p4_gfx_rect(rect.x, rect.y, rect.w, rect.h, brd);

    view_start = clamp01(view_start);
    view_end   = clamp01(view_end);
    if (view_end <= view_start + 0.005f) { view_start = 0.0f; view_end = 1.0f; }
    float span = view_end - view_start;

    /* Highlight active slice region background */
    if (pk && pk->valid && pk->src_frames > 0 && slice_starts && active_slice >= 0 && active_slice < (int)num_slices) {
        float s0 = (float)slice_starts[active_slice] / (float)pk->src_frames;
        float s1 = (active_slice + 1 < (int)num_slices)
                   ? ((float)slice_starts[active_slice + 1] / (float)pk->src_frames) : 1.0f;
        int x0 = rect.x + 2 + (int)(((s0 - view_start) / span) * (float)(rect.w - 4));
        int x1 = rect.x + 2 + (int)(((s1 - view_start) / span) * (float)(rect.w - 4));
        if (x0 < rect.x + 2) x0 = rect.x + 2;
        if (x1 > rect.x + rect.w - 2) x1 = rect.x + rect.w - 2;
        if (x1 > x0) {
            p4_gfx_fill_rect(x0, rect.y + 2, x1 - x0, rect.h - 4, hi_bg);
        }
    }

    p4_gfx_hline(rect.x + 2, cy, rect.w - 4, mid);
    if (!pk || !pk->valid) return;

    int draw_w = rect.w - 4;
    float half_h = (float)(rect.h - 8) * 0.5f;
    for (int px = 0; px < draw_w; px++) {
        float norm = view_start + ((float)px / (float)draw_w) * span;
        int bin = (int)(norm * (float)(P4_WAV_PEAKS_BINS - 1));
        if (bin < 0) bin = 0;
        if (bin >= P4_WAV_PEAKS_BINS) bin = P4_WAV_PEAKS_BINS - 1;
        int y_top = cy - (int)(((float)pk->max_v[bin] / 127.0f) * half_h);
        int y_bot = cy - (int)(((float)pk->min_v[bin] / 127.0f) * half_h);
        if (y_bot <= y_top) y_bot = y_top + 1;
        p4_gfx_vline(rect.x + 2 + px, y_top, y_bot - y_top, wave_col);
    }

    /* Draw slice boundary markers */
    if (slice_starts && pk->src_frames > 0) {
        uint16_t sl_col = p4_rgb565(251, 191, 36);
        for (uint8_t i = 0; i < num_slices; i++) {
            float sn = (float)slice_starts[i] / (float)pk->src_frames;
            if (sn < view_start || sn > view_end) continue;
            int sx = rect.x + 2 + (int)(((sn - view_start) / span) * (float)draw_w);
            p4_gfx_vline(sx, rect.y + 2, rect.h - 4, (i == (uint8_t)active_slice) ? p4_rgb565(255, 255, 255) : sl_col);
        }
    }

    /* Draw live playhead cursor */
    if (playhead_norm >= view_start && playhead_norm <= view_end) {
        int cx = rect.x + 2 + (int)(((playhead_norm - view_start) / span) * (float)draw_w);
        p4_gfx_fill_rect(cx - 1, rect.y + 2, 3, rect.h - 4, p4_rgb565(244, 63, 94));
    }
}
