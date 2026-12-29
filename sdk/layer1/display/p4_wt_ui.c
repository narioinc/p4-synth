#include "p4synth/p4_wt_ui.h"
#include "esp_timer.h"
#include <stdio.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline bool pt_in_rect(p4_ui_rect_t r, int x, int y)
{
    return (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
}

p4_wt_ui_theme_t p4_wt_ui_theme_default(void)
{
    p4_wt_ui_theme_t t = {
        .bg           = p4_rgb565(8, 12, 22),
        .grid         = p4_rgb565(28, 38, 58),
        .border       = p4_rgb565(54, 76, 114),
        .wave_col     = p4_rgb565(56, 189, 248),  /* Cyan */
        .ghost_col    = p4_rgb565(46, 62, 88),    /* Muted slate */
        .accent_col   = p4_rgb565(251, 191, 36),  /* Amber */
        .handle_col   = p4_rgb565(167, 139, 250), /* Violet */
        .guard_ok_col = p4_rgb565(52, 211, 153),  /* Emerald */
        .text_col     = p4_rgb565(226, 232, 240),
    };
    return t;
}

/* ============================================================================
 * 1. Isometric 2.5D / 3D Wavetable Cascade Viewer (1D Horizon Occlusion)
 * ============================================================================ */

void p4_ui_wt_3d_init(p4_ui_wt_3d_view_t *v, p4_ui_rect_t rect)
{
    if (!v) return;
    memset(v, 0, sizeof(*v));
    v->rect       = rect;
    v->morph      = 0.0f;
    v->warp       = 0.0f;
    v->warp_mode  = P4_WT_WARP_NONE;
    v->max_slices = 16;
    v->theme      = p4_wt_ui_theme_default();
}

void p4_ui_wt_3d_draw(const p4_ui_wt_3d_view_t *v, const p4_wavetable_bank_t *bank)
{
    if (!v || v->rect.w < 40 || v->rect.h < 32) return;
    p4_ui_rect_t r = v->rect;
    p4_wt_ui_theme_t th = v->theme;

    p4_gfx_fill_rect(r.x, r.y, r.w, r.h, th.bg);
    p4_gfx_rect(r.x, r.y, r.w, r.h, th.border);

    if (!bank || !bank->frames || bank->num_frames == 0) return;

    int slices = v->max_slices;
    if (slices < 4) slices = 4;
    if (slices > 24) slices = 24;
    if (slices > (int)bank->num_frames) slices = (int)bank->num_frames;

    /* Isometric perspective geometry: front slice at bottom-left, rear at top-right */
    int pad_x = (r.w > 300) ? 18 : 6;
    int pad_y = (r.h > 180) ? 24 : 10;
    int depth_dx = (r.w - 2 * pad_x) / 5;
    int depth_dy = (r.h - 2 * pad_y) / 2;
    int slice_w  = (r.w - 2 * pad_x) - depth_dx;
    if (slice_w < 24) slice_w = 24;
    float amp_h  = (float)(r.h - 2 * pad_y - depth_dy) * 0.44f;
    if (amp_h < 8.0f) amp_h = 8.0f;

    /* 1D horizon occlusion array (static Core 0 BSS so 3.5 KB FreeRTOS main stack never overflows) */
    static int16_t y_min[1280];
    static int16_t y_max[1280];
    int rw = (r.w > 1280) ? 1280 : r.w;
    for (int i = 0; i < rw; i++) {
        y_min[i] = (int16_t)(r.y + r.h - 1);
        y_max[i] = (int16_t)r.y;
    }

    int active_slice = (int)(clampf(v->morph, 0.0f, 1.0f) * (float)(slices - 1) + 0.5f);
    int base_x0 = r.x + pad_x;
    int base_y0 = r.y + r.h - pad_y - (int)amp_h;

    /* Draw front-to-back (s = 0 is front/morph=0, s = slices-1 is rear/morph=1) */
    for (int s = 0; s < slices; s++) {
        float z = (slices > 1) ? ((float)s / (float)(slices - 1)) : 0.0f;
        uint16_t fidx = (uint16_t)(z * (float)(bank->num_frames - 1u) + 0.5f);
        const float *frame = p4_wt_bank_frame_ptr(bank, 0, fidx);
        if (!frame) continue;

        int sx = base_x0 + (int)(z * (float)depth_dx);
        int sy = base_y0 - (int)(z * (float)depth_dy);

        bool is_act = (s == active_slice);
        /* Depth-faded cyan/blue for non-active slices */
        uint8_t alpha = (uint8_t)(220 - (int)(z * 140.0f));
        uint16_t col = is_act ? th.accent_col : p4_gfx_blend565(th.wave_col, th.bg, alpha);

        int prev_x = sx;
        int prev_y = sy - (int)(frame[0] * amp_h);
        for (int px = 0; px < slice_w; px += 2) {
            int idx = (px * P4_WT_FRAME_LEN) / slice_w;
            if (idx >= P4_WT_FRAME_LEN) idx = P4_WT_FRAME_LEN - 1;
            int x = sx + px;
            int y = sy - (int)(frame[idx] * amp_h);
            int lx = x - r.x;
            if (lx >= 1 && lx < rw - 1) {
                bool visible = is_act || (y <= y_min[lx]) || (y >= y_max[lx]);
                if (visible && px > 0) {
                    if (is_act) {
                        p4_gfx_line(prev_x, prev_y, x, y, col);
                        p4_gfx_line(prev_x, prev_y + 1, x, y + 1, col);
                    } else {
                        p4_gfx_line(prev_x, prev_y, x, y, col);
                    }
                }
                if (y < y_min[lx]) y_min[lx] = (int16_t)y;
                if (y > y_max[lx]) y_max[lx] = (int16_t)y;
                if (lx + 1 < rw - 1) {
                    if (y < y_min[lx + 1]) y_min[lx + 1] = (int16_t)y;
                    if (y > y_max[lx + 1]) y_max[lx + 1] = (int16_t)y;
                }
            }
            prev_x = x;
            prev_y = y;
        }
    }

    /* Overlay live post-warp highlight at exact morph position */
    if (v->warp_mode != P4_WT_WARP_NONE && fabsf(v->warp) > 0.01f) {
        float z = clampf(v->morph, 0.0f, 1.0f);
        int sx = base_x0 + (int)(z * (float)depth_dx);
        int sy = base_y0 - (int)(z * (float)depth_dy);
        static float wpts[128];
        p4_wt_preview_warped_cycle(bank, v->morph, v->warp_mode, v->warp, wpts, 128);
        int px0 = sx;
        int py0 = sy - (int)(wpts[0] * amp_h);
        for (int k = 1; k < 128; k++) {
            int px1 = sx + (k * slice_w) / 127;
            int py1 = sy - (int)(wpts[k] * amp_h);
            p4_gfx_line(px0, py0, px1, py1, th.guard_ok_col);
            px0 = px1; py0 = py1;
        }
    }

    /* Right-side vertical morph rail */
    int rail_x = r.x + r.w - 8;
    int rail_y = r.y + 8;
    int rail_h = r.h - 16;
    p4_gfx_fill_rect(rail_x, rail_y, 4, rail_h, th.grid);
    int my = rail_y + rail_h - 1 - (int)(clampf(v->morph, 0.0f, 1.0f) * (float)(rail_h - 6));
    p4_gfx_fill_rect(rail_x - 2, my, 8, 6, th.accent_col);

    if (r.w >= 200) {
        int sc = (r.w > 400) ? 2 : 1;
        const char *ttl = (v->title && v->title[0]) ? v->title : "3D TABLE";
        int tx = r.x + 8;
        p4_gfx_text(tx, r.y + 6, ttl, th.wave_col, th.bg, sc);
        tx += ((int)strlen(ttl) + 1) * 6 * sc;

        char hdr[40];
        snprintf(hdr, sizeof(hdr), "M:%d%% %s:%d%%",
                 (int)(v->morph * 100.0f), p4_wt_warp_name(v->warp_mode), (int)(v->warp * 100.0f));
        p4_gfx_text(tx, r.y + 6, hdr, th.accent_col, th.bg, sc);
    }
}

bool p4_ui_wt_3d_touch(p4_ui_wt_3d_view_t *v, const p4_touch_event_t *ev)
{
    if (!v || !ev) return false;
    if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        v->dragging = false;
        return false;
    }
    if (ev->type == P4_TOUCH_DOWN) {
        if (!pt_in_rect(v->rect, ev->x, ev->y)) return false;
        v->dragging = true;
    }
    if (!v->dragging) return false;

    float nx = clampf((float)(ev->x - v->rect.x) / (float)(v->rect.w - 1), 0.0f, 1.0f);
    float ny = clampf(1.0f - (float)(ev->y - v->rect.y) / (float)(v->rect.h - 1), 0.0f, 1.0f);
    v->morph = ny;
    v->warp  = nx * 2.0f - 1.0f;
    return true;
}

/* ============================================================================
 * 2. Dual-Mode Freehand & Parametric Wave Section Touch Editor
 * ============================================================================ */

void p4_ui_wt_editor_init(p4_ui_wt_wave_editor_t *w, p4_ui_rect_t rect)
{
    if (!w) return;
    memset(w, 0, sizeof(*w));
    w->rect      = rect;
    w->mode      = P4_WT_EDIT_FREEHAND;
    w->last_idx  = -1;
    w->drag_sec  = -1;
    w->theme     = p4_wt_ui_theme_default();
}

void p4_ui_wt_editor_draw(const p4_ui_wt_wave_editor_t *w, const p4_wt_editable_t *ed)
{
    if (!w || w->rect.w < 40 || w->rect.h < 32) return;
    p4_ui_rect_t r = w->rect;
    p4_wt_ui_theme_t th = w->theme;
    int cy = r.y + r.h / 2;
    float half_h = (float)(r.h - 16) * 0.5f;
    int inner_w = r.w - 8;

    p4_gfx_fill_rect(r.x, r.y, r.w, r.h, th.bg);
    p4_gfx_rect(r.x, r.y, r.w, r.h, th.border);

    /* Horizontal & vertical musical grid lines */
    int vdivs = (ed && ed->guardrails.snap_x_div >= 4) ? ed->guardrails.snap_x_div : 8;
    for (int i = 1; i < vdivs; i++) {
        int gx = r.x + 4 + (inner_w * i) / vdivs;
        p4_gfx_vline(gx, r.y + 1, r.h - 2, th.grid);
    }
    p4_gfx_hline(r.x + 1, cy - (int)(half_h * 0.5f), r.w - 2, th.grid);
    p4_gfx_hline(r.x + 1, cy + (int)(half_h * 0.5f), r.w - 2, th.grid);
    p4_gfx_hline(r.x + 1, cy, r.w - 2, th.border); /* Zero-crossing centerline */

    if (!ed || !ed->initialized) return;
    uint16_t fidx = ed->selected_frame % ed->bank.num_frames;
    const float *raw   = &ed->raw_frames[(size_t)fidx * P4_WT_FRAME_LEN];
    const float *baked = p4_wt_bank_frame_ptr(&ed->bank, 0, fidx);

    /* 1. Draw dim raw user stroke ghost (shows what guardrails smoothed/closed) */
    int px0 = r.x + 4;
    int py0 = cy - (int)(clampf(raw[0], -1.0f, 1.0f) * half_h);
    for (int px = 2; px < inner_w; px += 2) {
        int idx = (px * P4_WT_FRAME_LEN) / inner_w;
        int px1 = r.x + 4 + px;
        int py1 = cy - (int)(clampf(raw[idx], -1.0f, 1.0f) * half_h);
        p4_gfx_line(px0, py0, px1, py1, th.ghost_col);
        px0 = px1; py0 = py1;
    }

    /* 2. Draw bright guardrail-eased, bandlimited active waveform (2px step = 2x faster on 1280x720) */
    if (baked) {
        int step = (inner_w > 400) ? 2 : 1;
        px0 = r.x + 4;
        py0 = cy - (int)(clampf(baked[0], -1.0f, 1.0f) * half_h);
        for (int px = step; px < inner_w; px += step) {
            int idx = (px * P4_WT_FRAME_LEN) / inner_w;
            int px1 = r.x + 4 + px;
            int py1 = cy - (int)(clampf(baked[idx], -1.0f, 1.0f) * half_h);
            p4_gfx_line(px0, py0, px1, py1, th.wave_col);
            if (r.w >= 300) p4_gfx_line(px0, py0 + 1, px1, py1 + 1, th.wave_col);
            px0 = px1; py0 = py1;
        }
    }

    /* 3. Cyclic seam continuity markers at t=0 and t=1 */
    if (ed->guardrails.seam_mode != P4_WT_SEAM_NONE) {
        int sy0 = cy - (int)(clampf(baked ? baked[0] : 0.0f, -1.0f, 1.0f) * half_h);
        p4_gfx_fill_circle(r.x + 4, sy0, 4, th.guard_ok_col);
        p4_gfx_fill_circle(r.x + 4 + inner_w - 1, sy0, 4, th.guard_ok_col);
    }

    /* 4. In SECTIONS mode: draw draggable breakpoints & mid-segment tension handles */
    if (w->mode == P4_WT_EDIT_SECTIONS) {
        const p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
        float x_prev = 0.0f;
        for (int s = 0; s < sl->num_sections; s++) {
            const p4_wt_section_t *sec = &sl->sections[s];
            int sx0 = r.x + 4 + (int)(x_prev * (float)inner_w);
            int sx1 = r.x + 4 + (int)(sec->x_end * (float)inner_w);
            int sy0 = cy - (int)(sec->y_start * half_h);
            int sy1 = cy - (int)(sec->y_end   * half_h);
            bool act = (s == w->drag_sec);

            /* Section divider */
            p4_gfx_vline(sx1, r.y + 4, r.h - 8, p4_gfx_blend565(th.accent_col, th.bg, 90));

            /* End breakpoint square handle */
            uint16_t ncol = act ? p4_rgb565(255, 255, 255) : th.accent_col;
            p4_gfx_fill_rect(sx1 - 5, sy1 - 5, 11, 11, ncol);
            p4_gfx_rect(sx1 - 5, sy1 - 5, 11, 11, th.bg);

            /* Mid-section tension circle handle */
            int mx = (sx0 + sx1) / 2;
            int my = (sy0 + sy1) / 2 - (int)(sec->tension * half_h * 0.45f);
            my = (my < r.y + 8) ? (r.y + 8) : ((my > r.y + r.h - 8) ? (r.y + r.h - 8) : my);
            p4_gfx_fill_circle(mx, my, 5, act ? th.accent_col : th.handle_col);
            p4_gfx_circle(mx, my, 5, p4_rgb565(255, 255, 255));

            x_prev = sec->x_end;
        }
    }

    /* Status caption */
    if (r.w >= 200) {
        char cap[64];
        if (w->mode == P4_WT_EDIT_SECTIONS) {
            const p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
            int si = (w->drag_sec >= 0 && w->drag_sec < sl->num_sections) ? w->drag_sec : 0;
            snprintf(cap, sizeof(cap), "SECTIONS(%d) [%s]  GUARD:%s",
                     sl->num_sections,
                     sl->num_sections ? p4_wt_sec_type_name(sl->sections[si].type) : "-",
                     p4_wt_guard_name(ed->guard_preset));
        } else {
            snprintf(cap, sizeof(cap), "DRAW F%02d  GUARD:%s  SEAM:OK",
                     (int)fidx + 1, p4_wt_guard_name(ed->guard_preset));
        }
        p4_gfx_text(r.x + 10, r.y + 6, cap, th.text_col, th.bg, (r.w > 400) ? 2 : 1);
    }
}

bool p4_ui_wt_editor_touch(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed, const p4_touch_event_t *ev)
{
    if (!w || !ed || !ed->initialized || !ev) return false;
    uint16_t fidx = ed->selected_frame % ed->bank.num_frames;
    p4_ui_rect_t r = w->rect;
    int inner_w = r.w - 8;
    int cy = r.y + r.h / 2;
    float half_h = (float)(r.h - 16) * 0.5f;

    if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        bool was = w->dragging;
        w->dragging = false;
        w->last_idx = -1;
        if (was) {
            if (w->mode == P4_WT_EDIT_SECTIONS) p4_wt_editable_commit_sections(ed, fidx);
            else p4_wt_editable_commit_frame(ed, fidx);
        }
        return was;
    }

    if (ev->type == P4_TOUCH_DOWN) {
        if (!pt_in_rect(r, ev->x, ev->y)) return false;
        w->dragging = true;
        w->last_idx = -1;

        if (w->mode == P4_WT_EDIT_SECTIONS) {
            /* Hit-test nearest breakpoint or mid-section tension handle */
            p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
            int best_d2 = 34 * 34;
            w->drag_sec = -1;
            float x_prev = 0.0f;
            for (int s = 0; s < sl->num_sections; s++) {
                p4_wt_section_t *sec = &sl->sections[s];
                int sx0 = r.x + 4 + (int)(x_prev * (float)inner_w);
                int sx1 = r.x + 4 + (int)(sec->x_end * (float)inner_w);
                int sy0 = cy - (int)(sec->y_start * half_h);
                int sy1 = cy - (int)(sec->y_end   * half_h);
                int mx  = (sx0 + sx1) / 2;
                int my  = (sy0 + sy1) / 2 - (int)(sec->tension * half_h * 0.45f);

                int d2_end = (ev->x - sx1) * (ev->x - sx1) + (ev->y - sy1) * (ev->y - sy1);
                int d2_mid = (ev->x - mx)  * (ev->x - mx)  + (ev->y - my)  * (ev->y - my);
                if (d2_end < best_d2) { best_d2 = d2_end; w->drag_sec = (int8_t)s; w->drag_part = 0; }
                if (d2_mid < best_d2) { best_d2 = d2_mid; w->drag_sec = (int8_t)s; w->drag_part = 1; }
                x_prev = sec->x_end;
            }
            return (w->drag_sec >= 0);
        }
    }

    if (!w->dragging) return false;

    float nx = clampf((float)(ev->x - (r.x + 4)) / (float)inner_w, 0.0f, 1.0f);
    float ny = clampf((float)(cy - ev->y) / half_h, -1.0f, 1.0f);

    if (w->mode == P4_WT_EDIT_FREEHAND) {
        float *raw = &ed->raw_frames[(size_t)fidx * P4_WT_FRAME_LEN];
        int idx = (int)(nx * (float)(P4_WT_FRAME_LEN - 1));
        if (w->last_idx < 0) {
            /* Paint a soft 16-sample brush footprint on initial tap */
            for (int k = -8; k <= 8; k++) {
                int j = idx + k;
                if (j >= 0 && j < P4_WT_FRAME_LEN) raw[j] = ny;
            }
        } else {
            /* Smooth C1 cosine-eased stroke bridge across skipped touch columns */
            int i0 = w->last_idx, i1 = idx;
            float y0 = w->last_y, y1 = ny;
            if (i0 > i1) { int ti = i0; i0 = i1; i1 = ti; float ty = y0; y0 = y1; y1 = ty; }
            int span = i1 - i0;
            if (span == 0) {
                raw[i0] = y1;
            } else {
                for (int j = i0; j <= i1; j++) {
                    float t = (float)(j - i0) / (float)span;
                    float g = t * t * (3.0f - 2.0f * t); /* Smoothstep stroke fill (zero overshoot!) */
                    raw[j] = y0 + g * (y1 - y0);
                }
            }
        }
        w->last_idx = (int16_t)idx;
        w->last_y   = ny;
        /* Throttle FFT mipmap baking to 25 Hz during active drag (0 ms lag on raw stroke!) */
        static uint64_t s_last_ed_commit_us = 0;
        uint64_t now_us = (uint64_t)esp_timer_get_time();
        if (now_us - s_last_ed_commit_us >= 40000ULL || ev->type == P4_TOUCH_DOWN) {
            s_last_ed_commit_us = now_us;
            p4_wt_editable_commit_frame(ed, fidx);
        }
        return true;
    } else if (w->drag_sec >= 0) {
        p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
        int s = w->drag_sec;
        if (s >= sl->num_sections) return false;
        p4_wt_section_t *sec = &sl->sections[s];
        if (w->drag_part == 0) {
            /* Drag end breakpoint (x, y) while preserving contiguous neighbors */
            if (s < sl->num_sections - 1) {
                float lo = (s > 0) ? (sl->sections[s - 1].x_end + 0.04f) : 0.04f;
                float hi = sl->sections[s + 1].x_end - 0.04f;
                sec->x_end = clampf(nx, lo, hi);
                sl->sections[s + 1].y_start = ny;
            }
            sec->y_end = ny;
        } else {
            /* Drag mid-section tension handle */
            float mid_y = 0.5f * (sec->y_start + sec->y_end);
            sec->tension = clampf((ny - mid_y) * 2.0f, -1.0f, 1.0f);
        }
        static uint64_t s_last_sec_commit_us = 0;
        uint64_t now_us = (uint64_t)esp_timer_get_time();
        if (now_us - s_last_sec_commit_us >= 40000ULL || ev->type == P4_TOUCH_DOWN) {
            s_last_sec_commit_us = now_us;
            p4_wt_editable_commit_sections(ed, fidx);
        }
        return true;
    }
    return false;
}

bool p4_ui_wt_editor_cycle_sec_type(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed)
{
    if (!w || !ed || !ed->initialized) return false;
    uint16_t fidx = ed->selected_frame % ed->bank.num_frames;
    p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
    if (sl->num_sections == 0) return false;
    int s = (w->drag_sec >= 0 && w->drag_sec < sl->num_sections) ? w->drag_sec : 0;
    sl->sections[s].type = (p4_wt_sec_type_t)(((int)sl->sections[s].type + 1) % P4_WT_SEC_COUNT);
    return p4_wt_editable_commit_sections(ed, fidx);
}

bool p4_ui_wt_editor_split_section(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed)
{
    if (!w || !ed || !ed->initialized) return false;
    uint16_t fidx = ed->selected_frame % ed->bank.num_frames;
    p4_wt_section_list_t *sl = &ed->sec_lists[fidx];
    if (sl->num_sections == 0 || sl->num_sections >= P4_WT_MAX_SECTIONS) return false;

    int s = (w->drag_sec >= 0 && w->drag_sec < sl->num_sections) ? w->drag_sec : 0;
    float x0 = (s > 0) ? sl->sections[s - 1].x_end : 0.0f;
    float x1 = sl->sections[s].x_end;
    float xm = 0.5f * (x0 + x1);
    float ym = 0.5f * (sl->sections[s].y_start + sl->sections[s].y_end);

    for (int k = sl->num_sections; k > s + 1; k--) {
        sl->sections[k] = sl->sections[k - 1];
    }
    sl->sections[s + 1] = sl->sections[s];
    sl->sections[s + 1].y_start = ym;
    sl->sections[s].x_end = xm;
    sl->sections[s].y_end = ym;
    sl->num_sections++;
    w->drag_sec = (int8_t)s;
    return p4_wt_editable_commit_sections(ed, fidx);
}

/* ============================================================================
 * 3. Interactive FFT Harmonic Magnitude & Phase Bar Editor (H1..H64)
 * ============================================================================ */

void p4_ui_wt_harmonics_init(p4_ui_wt_harmonics_t *h, p4_ui_rect_t rect, uint8_t bars)
{
    if (!h) return;
    memset(h, 0, sizeof(*h));
    h->rect         = rect;
    h->visible_bars = (bars >= 8 && bars <= P4_WT_EDIT_HARMONICS) ? bars : 32;
    h->show_phase   = true;
    h->theme        = p4_wt_ui_theme_default();
}

void p4_ui_wt_harmonics_draw(const p4_ui_wt_harmonics_t *h, const p4_wt_editable_t *ed)
{
    if (!h || h->rect.w < 40 || h->rect.h < 32) return;
    p4_ui_rect_t r = h->rect;
    p4_wt_ui_theme_t th = h->theme;

    p4_gfx_fill_rect(r.x, r.y, r.w, r.h, th.bg);
    p4_gfx_rect(r.x, r.y, r.w, r.h, th.border);
    if (!ed || !ed->initialized) return;

    int n = h->visible_bars;
    int inner_w = r.w - 8;
    if (n * 3 > inner_w) n = inner_w / 3;
    if (n < 8) n = 8;
    if (n > P4_WT_EDIT_HARMONICS) n = P4_WT_EDIT_HARMONICS;

    int mag_top = r.y + (r.h > 140 ? 22 : 6);
    int mag_h   = h->show_phase ? (int)((float)(r.h - (mag_top - r.y) - 8) * 0.72f)
                                : (r.h - (mag_top - r.y) - 6);
    int ph_top  = mag_top + mag_h + 4;
    int ph_h    = r.y + r.h - 4 - ph_top;

    if (h->show_phase && ph_h >= 12) {
        p4_gfx_hline(r.x + 2, ph_top - 2, r.w - 4, th.border);
        p4_gfx_hline(r.x + 2, ph_top + ph_h / 2, r.w - 4, th.grid);
    }

    int step = inner_w / n;
    int bw   = (step > 2) ? (step - 1) : 1;

    for (int i = 0; i < n; i++) {
        int bx = r.x + 4 + i * step;
        float mag = clampf(ed->harm_mag[i], 0.0f, 1.0f);
        int bh = (int)(mag * (float)mag_h);
        uint16_t bcol = ((i & 1) == 0) ? th.wave_col : th.handle_col;
        if (i == 0) bcol = th.accent_col; /* Highlight Fundamental H1 */
        if (bh > 0) {
            p4_gfx_fill_rect(bx, mag_top + mag_h - bh, bw, bh, bcol);
            p4_gfx_fill_rect(bx, mag_top + mag_h - bh, bw, 2, p4_rgb565(255, 255, 255));
        } else {
            p4_gfx_fill_rect(bx, mag_top + mag_h - 1, bw, 1, th.grid);
        }

        if (h->show_phase && ph_h >= 12) {
            float pnorm = clampf(ed->harm_phase[i] / (float)M_PI, -1.0f, 1.0f);
            int pmid = ph_top + ph_h / 2;
            int ph_px = (int)(pnorm * (float)(ph_h / 2 - 1));
            if (ph_px > 0) p4_gfx_fill_rect(bx, pmid - ph_px, bw, ph_px, th.guard_ok_col);
            else if (ph_px < 0) p4_gfx_fill_rect(bx, pmid, bw, -ph_px, th.accent_col);
        }
    }

    if (r.h > 140) {
        char lbl[48];
        snprintf(lbl, sizeof(lbl), "FFT HARMONICS H1..H%d  (TOP:MAG  BOT:PHASE)", n);
        p4_gfx_text(r.x + 8, r.y + 4, lbl, th.accent_col, th.bg, (r.w > 400) ? 2 : 1);
    }
}

bool p4_ui_wt_harmonics_touch(p4_ui_wt_harmonics_t *h, p4_wt_editable_t *ed, const p4_touch_event_t *ev)
{
    if (!h || !ed || !ed->initialized || !ev) return false;
    p4_ui_rect_t r = h->rect;

    if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        bool was = h->dragging;
        h->dragging = false;
        if (was) p4_wt_editable_commit_harmonics(ed, ed->selected_frame % ed->bank.num_frames);
        return was;
    }
    if (ev->type == P4_TOUCH_DOWN) {
        if (!pt_in_rect(r, ev->x, ev->y)) return false;
        h->dragging = true;
    }
    if (!h->dragging) return false;

    int n = h->visible_bars;
    int inner_w = r.w - 8;
    if (n * 3 > inner_w) n = inner_w / 3;
    if (n < 8) n = 8;
    if (n > P4_WT_EDIT_HARMONICS) n = P4_WT_EDIT_HARMONICS;

    int step = inner_w / n;
    int idx = (ev->x - (r.x + 4)) / (step > 0 ? step : 1);
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;

    int mag_top = r.y + (r.h > 140 ? 22 : 6);
    int mag_h   = h->show_phase ? (int)((float)(r.h - (mag_top - r.y) - 8) * 0.72f)
                                : (r.h - (mag_top - r.y) - 6);
    int ph_top  = mag_top + mag_h + 4;
    int ph_h    = r.y + r.h - 4 - ph_top;

    if (h->show_phase && ph_h >= 12 && ev->y >= ph_top) {
        float pnorm = clampf(1.0f - 2.0f * (float)(ev->y - ph_top) / (float)ph_h, -1.0f, 1.0f);
        ed->harm_phase[idx] = pnorm * (float)M_PI;
    } else {
        float mag = clampf(1.0f - (float)(ev->y - mag_top) / (float)mag_h, 0.0f, 1.0f);
        ed->harm_mag[idx] = (mag < 0.03f) ? 0.0f : mag;
    }
    static uint64_t s_last_hm_commit_us = 0;
    uint64_t now_us = (uint64_t)esp_timer_get_time();
    if (now_us - s_last_hm_commit_us >= 40000ULL || ev->type == P4_TOUCH_DOWN) {
        s_last_hm_commit_us = now_us;
        p4_wt_editable_commit_harmonics(ed, ed->selected_frame % ed->bank.num_frames);
    }
    return true;
}

/* ============================================================================
 * 4. Live Pre/Post-Warp Cycle Preview Scope
 * ============================================================================ */

void p4_ui_wt_draw_warp_scope(p4_ui_rect_t rect, const p4_wavetable_bank_t *bank,
                              float morph, p4_wt_warp_mode_t warp_mode, float warp,
                              const p4_wt_ui_theme_t *theme)
{
    if (rect.w < 24 || rect.h < 20) return;
    p4_wt_ui_theme_t th = theme ? *theme : p4_wt_ui_theme_default();
    int cy = rect.y + rect.h / 2;
    float half_h = (float)(rect.h - 8) * 0.5f;
    int iw = rect.w - 4;

    p4_gfx_fill_rect(rect.x, rect.y, rect.w, rect.h, th.bg);
    p4_gfx_rect(rect.x, rect.y, rect.w, rect.h, th.border);
    p4_gfx_hline(rect.x + 1, cy, rect.w - 2, th.grid);

    if (!bank || !bank->frames) return;
    static float dry[128], wet[128];
    p4_wt_preview_warped_cycle(bank, morph, P4_WT_WARP_NONE, 0.0f, dry, 128);
    p4_wt_preview_warped_cycle(bank, morph, warp_mode, warp, wet, 128);

    int x0 = rect.x + 2;
    int yd0 = cy - (int)(dry[0] * half_h);
    int yw0 = cy - (int)(wet[0] * half_h);
    for (int i = 1; i < 128; i++) {
        int x1  = rect.x + 2 + (i * iw) / 127;
        int yd1 = cy - (int)(dry[i] * half_h);
        int yw1 = cy - (int)(wet[i] * half_h);
        p4_gfx_line(x0, yd0, x1, yd1, th.ghost_col);
        p4_gfx_line(x0, yw0, x1, yw1, th.wave_col);
        x0 = x1; yd0 = yd1; yw0 = yw1;
    }
}

/* ============================================================================
 * 5. Multi-Frame Keyframe Filmstrip
 * ============================================================================ */

void p4_ui_wt_draw_filmstrip(p4_ui_rect_t rect, const p4_wt_editable_t *ed,
                             float live_morph, const p4_wt_ui_theme_t *theme)
{
    if (!ed || !ed->initialized || rect.w < 48 || rect.h < 18) return;
    p4_wt_ui_theme_t th = theme ? *theme : p4_wt_ui_theme_default();
    uint16_t nf = ed->bank.num_frames;
    if (nf > 16) nf = 16;

    p4_gfx_fill_rect(rect.x, rect.y, rect.w, rect.h, th.bg);
    int cw = rect.w / (int)nf;
    if (cw < 8) cw = 8;

    int morph_idx = (int)(clampf(live_morph, 0.0f, 1.0f) * (float)(nf - 1u) + 0.5f);
    for (uint16_t f = 0; f < nf; f++) {
        int cx = rect.x + (int)f * cw;
        int w  = cw - 2;
        bool is_sel   = (f == ed->selected_frame);
        bool is_morph = ((int)f == morph_idx);
        uint16_t brd  = is_sel ? th.accent_col : (is_morph ? th.wave_col : th.border);
        uint16_t bg   = is_sel ? p4_rgb565(28, 36, 56) : th.bg;

        p4_gfx_fill_rect(cx + 1, rect.y + 1, w, rect.h - 2, bg);
        p4_gfx_rect(cx + 1, rect.y + 1, w, rect.h - 2, brd);

        const float *fr = p4_wt_bank_frame_ptr(&ed->bank, 0, f);
        if (fr && w >= 10) {
            int cy = rect.y + rect.h / 2;
            float hh = (float)(rect.h - 8) * 0.45f;
            int px0 = cx + 3;
            int py0 = cy - (int)(fr[0] * hh);
            int iw = w - 4;
            for (int px = 2; px < iw; px += 2) {
                int idx = (px * P4_WT_FRAME_LEN) / iw;
                int px1 = cx + 3 + px;
                int py1 = cy - (int)(fr[idx] * hh);
                p4_gfx_line(px0, py0, px1, py1, is_sel ? th.accent_col : th.wave_col);
                px0 = px1; py0 = py1;
            }
        }
    }
}

int p4_ui_wt_touch_filmstrip(p4_ui_rect_t rect, p4_wt_editable_t *ed, const p4_touch_event_t *ev)
{
    if (!ed || !ed->initialized || !ev || ev->type != P4_TOUCH_DOWN) return -1;
    if (!pt_in_rect(rect, ev->x, ev->y)) return -1;
    uint16_t nf = ed->bank.num_frames;
    if (nf > 16) nf = 16;
    int idx = ((ev->x - rect.x) * (int)nf) / rect.w;
    if (idx < 0) idx = 0;
    if (idx >= (int)nf) idx = (int)nf - 1;
    ed->selected_frame = (uint16_t)idx;
    p4_wt_editable_sync_harmonics(ed, ed->selected_frame);
    return idx;
}
