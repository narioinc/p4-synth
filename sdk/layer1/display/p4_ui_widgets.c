#include "p4synth/p4_ui_widgets.h"
#include <math.h>

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline bool pt_in_rect(p4_ui_rect_t r, int x, int y)
{
    return (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h);
}

void p4_ui_draw_xypad(const p4_ui_xypad_t *pad)
{
    if (!pad || pad->rect.w < 16 || pad->rect.h < 16) return;
    p4_ui_rect_t r = pad->rect;
    uint16_t bg   = p4_rgb565(16, 20, 28);
    uint16_t grid = p4_rgb565(36, 44, 58);
    uint16_t brd  = p4_rgb565(72, 86, 110);

    p4_gfx_fill_rect(r.x, r.y, r.w, r.h, bg);
    p4_gfx_rect(r.x, r.y, r.w, r.h, brd);

    /* 4x4 subtle crosshair grid */
    for (int i = 1; i < 4; i++) {
        p4_gfx_vline(r.x + (r.w * i) / 4, r.y + 1, r.h - 2, grid);
        p4_gfx_hline(r.x + 1, r.y + (r.h * i) / 4, r.w - 2, grid);
    }

    int px = r.x + 6 + (int)(clamp01(pad->x_val) * (float)(r.w - 12));
    int py = r.y + r.h - 6 - (int)(clamp01(pad->y_val) * (float)(r.h - 12));
    p4_gfx_hline(r.x + 1, py, r.w - 2, pad->accent_col);
    p4_gfx_vline(px, r.y + 1, r.h - 2, pad->accent_col);
    p4_gfx_fill_rect(px - 6, py - 6, 13, 13, pad->accent_col);
    p4_gfx_fill_rect(px - 3, py - 3, 7, 7, p4_rgb565(255, 255, 255));

    if (pad->label_x) {
        p4_gfx_text(r.x + 6, r.y + r.h - 14, pad->label_x, p4_rgb565(180, 195, 215), bg, 1);
    }
    if (pad->label_y) {
        p4_gfx_text(r.x + 6, r.y + 5, pad->label_y, p4_rgb565(180, 195, 215), bg, 1);
    }
}

bool p4_ui_touch_xypad(p4_ui_xypad_t *pad, int tx, int ty)
{
    if (!pad || !pt_in_rect(pad->rect, tx, ty)) return false;
    pad->x_val = clamp01((float)(tx - pad->rect.x) / (float)(pad->rect.w - 1));
    pad->y_val = clamp01(1.0f - (float)(ty - pad->rect.y) / (float)(pad->rect.h - 1));
    return true;
}

void p4_ui_draw_scope(p4_ui_rect_t rect, const float *samples, uint32_t count, uint16_t trace_col)
{
    if (rect.w < 16 || rect.h < 16) return;
    uint16_t bg   = p4_rgb565(12, 16, 22);
    uint16_t mid  = p4_rgb565(35, 46, 60);
    uint16_t brd  = p4_rgb565(64, 78, 98);
    int cy = rect.y + rect.h / 2;

    p4_gfx_fill_rect(rect.x, rect.y, rect.w, rect.h, bg);
    p4_gfx_rect(rect.x, rect.y, rect.w, rect.h, brd);
    p4_gfx_hline(rect.x + 1, cy, rect.w - 2, mid);

    if (!samples || count < 4) return;

    /* Rising-edge zero-crossing trigger search in first half of buffer */
    uint32_t trig = 0;
    uint32_t search_lim = count / 2;
    for (uint32_t i = 1; i < search_lim; i++) {
        if (samples[i - 1] <= 0.0f && samples[i] > 0.0f) {
            trig = i;
            break;
        }
    }

    uint32_t avail = count - trig;
    if (avail < 2) return;
    int draw_w = rect.w - 4;
    float half_h = (float)(rect.h - 6) * 0.5f;
    int prev_x = rect.x + 2;
    int prev_y = cy - (int)(fmaxf(-1.0f, fminf(1.0f, samples[trig])) * half_h);

    for (int px = 1; px < draw_w; px++) {
        uint32_t idx = trig + ((uint32_t)px * (avail - 1U)) / (uint32_t)draw_w;
        float v = fmaxf(-1.0f, fminf(1.0f, samples[idx]));
        int x = rect.x + 2 + px;
        int y = cy - (int)(v * half_h);
        p4_gfx_line(prev_x, prev_y, x, y, trace_col);
        prev_x = x;
        prev_y = y;
    }
}

void p4_ui_draw_spectrum(p4_ui_rect_t rect, const float *bins, uint16_t num_bins,
                         uint16_t bar_col, uint16_t peak_col)
{
    if (rect.w < 16 || rect.h < 16) return;
    uint16_t bg  = p4_rgb565(12, 16, 22);
    uint16_t brd = p4_rgb565(64, 78, 98);
    p4_gfx_fill_rect(rect.x, rect.y, rect.w, rect.h, bg);
    p4_gfx_rect(rect.x, rect.y, rect.w, rect.h, brd);

    if (!bins || num_bins == 0) return;
    int inner_w = rect.w - 4;
    int inner_h = rect.h - 4;
    int step = inner_w / (int)num_bins;
    if (step < 2) step = 2;
    int bar_w = (step > 2) ? (step - 1) : 1;

    for (uint16_t i = 0; i < num_bins; i++) {
        int bx = rect.x + 2 + (int)i * step;
        if (bx + bar_w > rect.x + rect.w - 2) break;
        float v = clamp01(bins[i]);
        int bh = (int)(v * (float)inner_h);
        if (bh > 0) {
            int by = rect.y + rect.h - 2 - bh;
            p4_gfx_fill_rect(bx, by, bar_w, bh, bar_col);
            p4_gfx_fill_rect(bx, by, bar_w, 2, peak_col);
        }
    }
}

void p4_ui_draw_adsr(const p4_ui_adsr_t *adsr)
{
    if (!adsr || adsr->rect.w < 32 || adsr->rect.h < 24) return;
    p4_ui_rect_t r = adsr->rect;
    uint16_t bg  = p4_rgb565(14, 18, 26);
    uint16_t brd = p4_rgb565(64, 78, 98);
    p4_gfx_fill_rect(r.x, r.y, r.w, r.h, bg);
    p4_gfx_rect(r.x, r.y, r.w, r.h, brd);

    int x0 = r.x + 6;
    int y_bot = r.y + r.h - 6;
    int y_top = r.y + 6;
    int iw = r.w - 12;
    int ih = r.h - 12;

    int xa = x0 + (int)(clamp01(adsr->a) * (float)(iw * 0.28f));
    int xd = xa + (int)(clamp01(adsr->d) * (float)(iw * 0.28f));
    int ys = y_bot - (int)(clamp01(adsr->s) * (float)ih);
    int xs = x0 + (int)((float)iw * 0.72f);
    if (xs < xd + 8) xs = xd + 8;
    int xr = xs + (int)(clamp01(adsr->r) * (float)(x0 + iw - xs));

    p4_gfx_line(x0, y_bot, xa, y_top, adsr->line_col);
    p4_gfx_line(xa, y_top, xd, ys,    adsr->line_col);
    p4_gfx_line(xd, ys,    xs, ys,    adsr->line_col);
    p4_gfx_line(xs, ys,    xr, y_bot, adsr->line_col);

    uint16_t node_col = p4_rgb565(255, 220, 80);
    p4_gfx_fill_rect(xa - 4, y_top - 4, 9, 9, (adsr->active_node == 0) ? node_col : adsr->line_col);
    p4_gfx_fill_rect(xd - 4, ys - 4,    9, 9, (adsr->active_node == 1) ? node_col : adsr->line_col);
    p4_gfx_fill_rect(xr - 4, y_bot - 4, 9, 9, (adsr->active_node == 2) ? node_col : adsr->line_col);
}

bool p4_ui_touch_adsr(p4_ui_adsr_t *adsr, int tx, int ty, bool pressed)
{
    if (!adsr) return false;
    if (!pressed) {
        adsr->active_node = -1;
        return false;
    }
    if (!pt_in_rect(adsr->rect, tx, ty)) return false;

    float nx = clamp01((float)(tx - adsr->rect.x) / (float)(adsr->rect.w - 1));
    float ny = clamp01(1.0f - (float)(ty - adsr->rect.y) / (float)(adsr->rect.h - 1));

    if (adsr->active_node < 0) {
        if (nx < 0.30f)      adsr->active_node = 0;
        else if (nx < 0.70f) adsr->active_node = 1;
        else                 adsr->active_node = 2;
    }

    if (adsr->active_node == 0) {
        adsr->a = clamp01(nx / 0.28f);
    } else if (adsr->active_node == 1) {
        adsr->d = clamp01((nx - adsr->a * 0.28f) / 0.28f);
        adsr->s = ny;
    } else {
        adsr->r = clamp01((nx - 0.72f) / 0.28f);
    }
    return true;
}

void p4_ui_draw_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols,
                         int active_idx, uint16_t root_col, uint16_t pad_col)
{
    if (rows == 0 || cols == 0 || rect.w < 16 || rect.h < 16) return;
    int cw = rect.w / (int)cols;
    int ch = rect.h / (int)rows;
    uint16_t brd = p4_rgb565(20, 26, 36);
    uint16_t hi  = p4_rgb565(255, 255, 255);

    for (uint8_t r = 0; r < rows; r++) {
        for (uint8_t c = 0; c < cols; c++) {
            int idx = (int)r * (int)cols + (int)c;
            int px = rect.x + (int)c * cw + 2;
            int py = rect.y + (int)r * ch + 2;
            int pw = cw - 4;
            int ph = ch - 4;
            uint16_t col = (idx == active_idx) ? hi : (((idx % 7) == 0) ? root_col : pad_col);
            p4_gfx_fill_rect(px, py, pw, ph, col);
            p4_gfx_rect(px, py, pw, ph, brd);
        }
    }
}

int p4_ui_touch_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols, int tx, int ty)
{
    if (rows == 0 || cols == 0 || !pt_in_rect(rect, tx, ty)) return -1;
    int c = ((tx - rect.x) * (int)cols) / rect.w;
    int r = ((ty - rect.y) * (int)rows) / rect.h;
    if (c < 0) c = 0;
    if (c >= (int)cols) c = (int)cols - 1;
    if (r < 0) r = 0;
    if (r >= (int)rows) r = (int)rows - 1;
    return r * (int)cols + c;
}
