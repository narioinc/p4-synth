#include "p4synth/p4_display.h"
#include "p4synth/p4_display_sinks.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "p4_display";

#define MAX_SINKS 4
#define P4_DISP_BAND_H   8
#define P4_DISP_MAX_BAND 96

static uint16_t *s_fb = NULL;      /* Draw framebuffer (UI renders here lock-free) */
static uint16_t *s_tx_fb = NULL;   /* Double-buffered frozen TX snapshot (tear-free!) */
static uint16_t s_w = 0;
static uint16_t s_h = 0;
static p4_display_sink_t s_sinks[MAX_SINKS];
static int s_num_sinks = 0;

static p4_display_mode_t s_mode = P4_DISPLAY_MODE_KCONFIG_DEFAULT;
static bool s_physical_active = false;
static bool s_virtual_active = false;
static SemaphoreHandle_t s_fb_mux = NULL;

static bool s_dirty = false;
static int s_dx0 = 0, s_dy0 = 0, s_dx1 = 0, s_dy1 = 0;

/* Per-band horizontal dirty extents for draw buffer & committed TX snapshot */
static uint16_t s_draw_bx0[P4_DISP_MAX_BAND];
static uint16_t s_draw_bx1[P4_DISP_MAX_BAND];
static uint16_t s_tx_bx0[P4_DISP_MAX_BAND];
static uint16_t s_tx_bx1[P4_DISP_MAX_BAND];

void p4_display_set_mode(p4_display_mode_t mode)
{
    s_mode = mode;
}

p4_display_mode_t p4_display_get_mode(void)
{
    return s_mode;
}

bool p4_display_is_physical_active(void)
{
    return s_physical_active;
}

bool p4_display_is_virtual_active(void)
{
    return s_virtual_active;
}

static void mark_dirty(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w; if (x1 > (int)s_w) x1 = s_w;
    int y1 = y + h; if (y1 > (int)s_h) y1 = s_h;
    if (x0 >= x1 || y0 >= y1) return;

    if (!s_dirty) {
        s_dx0 = x0; s_dy0 = y0; s_dx1 = x1; s_dy1 = y1;
        s_dirty = true;
    } else {
        if (x0 < s_dx0) s_dx0 = x0;
        if (y0 < s_dy0) s_dy0 = y0;
        if (x1 > s_dx1) s_dx1 = x1;
        if (y1 > s_dy1) s_dy1 = y1;
    }

    int b0 = y0 / P4_DISP_BAND_H;
    int b1 = (y1 + P4_DISP_BAND_H - 1) / P4_DISP_BAND_H;
    if (b1 > P4_DISP_MAX_BAND) b1 = P4_DISP_MAX_BAND;
    for (int b = b0; b < b1; b++) {
        if (s_draw_bx1[b] == 0) {
            s_draw_bx0[b] = (uint16_t)x0;
            s_draw_bx1[b] = (uint16_t)x1;
        } else {
            if ((uint16_t)x0 < s_draw_bx0[b]) s_draw_bx0[b] = (uint16_t)x0;
            if ((uint16_t)x1 > s_draw_bx1[b]) s_draw_bx1[b] = (uint16_t)x1;
        }
    }
}

esp_err_t p4_display_init(uint16_t width, uint16_t height)
{
    if (s_fb) {
        return ESP_OK;
    }
    if (!s_fb_mux) {
        s_fb_mux = xSemaphoreCreateMutex();
    }
    size_t bytes = (size_t)width * (size_t)height * sizeof(uint16_t);
    size_t aligned_bytes = (bytes + 63U) & ~63U; /* 64-byte L2 cache line alignment for PPA/DSI DMA */
    s_fb = (uint16_t *)heap_caps_aligned_calloc(64, 1, aligned_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_fb) {
        s_fb = (uint16_t *)heap_caps_aligned_calloc(64, 1, aligned_bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!s_fb) {
        return ESP_ERR_NO_MEM;
    }
    /* Only allocate second TX snapshot buffer for small virtual displays (<= 320x320);
     * native 1280x720 physical displays use the MIPI-DPI hardware framebuffer as backbuffer. */
    if ((uint32_t)width * (uint32_t)height <= (320u * 320u)) {
        s_tx_fb = (uint16_t *)heap_caps_aligned_calloc(64, 1, aligned_bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_tx_fb) {
        s_tx_fb = s_fb;
    }
    s_w = width;
    s_h = height;
    memset(s_draw_bx0, 0, sizeof(s_draw_bx0));
    memset(s_draw_bx1, 0, sizeof(s_draw_bx1));
    memset(s_tx_bx0, 0, sizeof(s_tx_bx0));
    memset(s_tx_bx1, 0, sizeof(s_tx_bx1));
    mark_dirty(0, 0, width, height);
    ESP_LOGI(TAG, "Framebuffer initialized: %ux%u RGB565 (%u bytes, %s, mode=%d)",
             width, height, (unsigned)bytes,
             (s_tx_fb != s_fb) ? "double-buffered" : "native-single", (int)s_mode);

    /* Auto-detect & attach Waveshare 7-DSI-TOUCH-A when mode is AUTO or PHYSICAL */
    if (s_mode == P4_DISPLAY_MODE_AUTO || s_mode == P4_DISPLAY_MODE_PHYSICAL) {
        if (p4_display_attach_waveshare_7dsi() == ESP_OK) {
            ESP_LOGI(TAG, "Physical Waveshare 7-DSI-TOUCH-A active (%ux%u) — WebUI Virtual Display disabled (controls remain active)",
                     width, height);
        } else if (s_mode == P4_DISPLAY_MODE_PHYSICAL) {
            ESP_LOGW(TAG, "Display mode is PHYSICAL-only, no Waveshare 7-DSI-TOUCH-A detected at boot");
        }
    }
    return ESP_OK;
}

esp_err_t p4_display_init_native(uint16_t virtual_w, uint16_t virtual_h)
{
    if (s_fb) return ESP_OK;
    if (virtual_w == 0) virtual_w = P4_DISPLAY_DEFAULT_W;
    if (virtual_h == 0) virtual_h = P4_DISPLAY_DEFAULT_H;

    if (s_mode == P4_DISPLAY_MODE_AUTO || s_mode == P4_DISPLAY_MODE_PHYSICAL) {
        if (p4_display_probe_waveshare_7dsi()) {
            /* Native 1:1 landscape resolution of Waveshare 7-DSI-TOUCH-A (1280x720) */
            return p4_display_init(1280, 720);
        }
    }
    return p4_display_init(virtual_w, virtual_h);
}

esp_err_t p4_display_register_sink(const p4_display_sink_t *sink)
{
    if (!sink || !sink->flush_rect || s_num_sinks >= MAX_SINKS) {
        return ESP_ERR_INVALID_ARG;
    }

    /* Enforce strict mutual exclusion: Physical Display OR WebUI Virtual Display, NEVER both! */
    if (sink->is_physical) {
        if (s_mode == P4_DISPLAY_MODE_VIRTUAL) {
            ESP_LOGW(TAG, "Skipping physical sink '%s': display mode is VIRTUAL-only",
                     sink->name ? sink->name : "physical");
            return ESP_ERR_NOT_SUPPORTED;
        }
        /* Evict any previously registered virtual display sinks */
        int dst = 0;
        for (int i = 0; i < s_num_sinks; i++) {
            if (s_sinks[i].is_physical) {
                s_sinks[dst++] = s_sinks[i];
            } else {
                ESP_LOGI(TAG, "Evicting virtual sink '%s' in favor of physical display '%s'",
                         s_sinks[i].name ? s_sinks[i].name : "virtual",
                         sink->name ? sink->name : "physical");
            }
        }
        s_num_sinks = dst;
        s_physical_active = true;
        s_virtual_active = false;
    } else {
        if (s_mode == P4_DISPLAY_MODE_PHYSICAL || s_physical_active) {
            ESP_LOGI(TAG, "Skipping virtual sink '%s': physical display is active (controls/knobs remain active on WebUI)",
                     sink->name ? sink->name : "virtual");
            return ESP_ERR_NOT_SUPPORTED;
        }
        s_virtual_active = true;
    }

    s_sinks[s_num_sinks++] = *sink;
    ESP_LOGI(TAG, "Registered %s display sink '%s' (%ux%u)",
             sink->is_physical ? "PHYSICAL" : "VIRTUAL",
             sink->name ? sink->name : "unnamed", sink->width, sink->height);
    return ESP_OK;
}

uint16_t *p4_display_fb(void) { return s_fb; }
const uint16_t *p4_display_tx_fb(void) { return s_tx_fb ? s_tx_fb : s_fb; }
uint16_t p4_display_width(void) { return s_w; }
uint16_t p4_display_height(void) { return s_h; }

bool p4_display_take_band_dirty(int band_idx, uint16_t *out_x0, uint16_t *out_x1)
{
    if (band_idx < 0 || band_idx >= P4_DISP_MAX_BAND) return false;
    uint16_t x0 = 0, x1 = 0;
    if (s_fb_mux) xSemaphoreTake(s_fb_mux, portMAX_DELAY);
    x0 = s_tx_bx0[band_idx];
    x1 = s_tx_bx1[band_idx];
    s_tx_bx0[band_idx] = 0;
    s_tx_bx1[band_idx] = 0;
    if (s_fb_mux) xSemaphoreGive(s_fb_mux);
    if (x1 <= x0) return false;
    if (out_x0) *out_x0 = x0;
    if (out_x1) *out_x1 = x1;
    return true;
}

void p4_display_blit_rect(int x, int y, int w, int h, const uint16_t *rgb565)
{
    if (!s_fb || !rgb565 || w <= 0 || h <= 0) return;
    for (int row = 0; row < h; row++) {
        int yy = y + row;
        if (yy < 0 || yy >= (int)s_h) continue;
        int x0 = x < 0 ? 0 : x;
        int x1 = x + w; if (x1 > (int)s_w) x1 = s_w;
        if (x0 < x1) {
            memcpy(&s_fb[yy * s_w + x0], &rgb565[row * w + (x0 - x)], (size_t)(x1 - x0) * sizeof(uint16_t));
        }
    }
    mark_dirty(x, y, w, h);
}

void p4_display_flush(bool force_full)
{
    if (!s_fb || s_num_sinks == 0) return;

    if (s_fb_mux) xSemaphoreTake(s_fb_mux, portMAX_DELAY);
    if (force_full) {
        mark_dirty(0, 0, s_w, s_h);
    }
    if (!s_dirty) {
        if (s_fb_mux) xSemaphoreGive(s_fb_mux);
        return;
    }

    int x = s_dx0, y = s_dy0, w = s_dx1 - s_dx0, h = s_dy1 - s_dy0;
    s_dirty = false;

    /* Commit dirty rows atomically from draw buffer -> frozen TX snapshot (eliminates tearing!) */
    if (s_tx_fb && s_tx_fb != s_fb && h > 0) {
        memcpy(&s_tx_fb[(size_t)y * (size_t)s_w],
               &s_fb[(size_t)y * (size_t)s_w],
               (size_t)h * (size_t)s_w * sizeof(uint16_t));
    }
    int max_b = (s_h + P4_DISP_BAND_H - 1) / P4_DISP_BAND_H;
    if (max_b > P4_DISP_MAX_BAND) max_b = P4_DISP_MAX_BAND;
    for (int b = 0; b < max_b; b++) {
        if (s_draw_bx1[b] > s_draw_bx0[b]) {
            if (s_tx_bx1[b] == 0) {
                s_tx_bx0[b] = s_draw_bx0[b];
                s_tx_bx1[b] = s_draw_bx1[b];
            } else {
                if (s_draw_bx0[b] < s_tx_bx0[b]) s_tx_bx0[b] = s_draw_bx0[b];
                if (s_draw_bx1[b] > s_tx_bx1[b]) s_tx_bx1[b] = s_draw_bx1[b];
            }
            s_draw_bx0[b] = 0;
            s_draw_bx1[b] = 0;
        }
    }
    if (s_fb_mux) xSemaphoreGive(s_fb_mux);

    const uint16_t *snap = p4_display_tx_fb();
    for (int i = 0; i < s_num_sinks; i++) {
        s_sinks[i].flush_rect(s_sinks[i].ctx, x, y, w, h, snap);
    }
}

static inline void fill_span_fast(uint16_t *dst, size_t count, uint16_t color)
{
    if (count == 0) return;
    /* Align to 8-byte boundary, then blast 64-bit (4x RGB565) words */
    while (count > 0 && (((uintptr_t)dst) & 7u) != 0) {
        *dst++ = color;
        count--;
    }
    uint64_t c16 = (uint64_t)color;
    uint64_t quad = c16 | (c16 << 16) | (c16 << 32) | (c16 << 48);
    uint64_t *d64 = (uint64_t *)dst;
    size_t n64 = count >> 2;
    while (n64--) {
        *d64++ = quad;
    }
    dst = (uint16_t *)d64;
    size_t rem = count & 3u;
    while (rem--) {
        *dst++ = color;
    }
}

void p4_gfx_clear(uint16_t color)
{
    if (!s_fb) return;
    size_t n = (size_t)s_w * (size_t)s_h;
    if ((color & 0xFFu) == (color >> 8)) {
        memset(s_fb, (int)(color & 0xFFu), n * sizeof(uint16_t));
    } else {
        fill_span_fast(s_fb, n, color);
    }
    mark_dirty(0, 0, s_w, s_h);
}

void p4_gfx_pixel(int x, int y, uint16_t color)
{
    if (!s_fb || x < 0 || y < 0 || x >= (int)s_w || y >= (int)s_h) return;
    s_fb[y * s_w + x] = color;
    mark_dirty(x, y, 1, 1);
}

void p4_gfx_hline(int x, int y, int w, uint16_t color)
{
    if (!s_fb || y < 0 || y >= (int)s_h || w <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int x1 = x + w; if (x1 > (int)s_w) x1 = s_w;
    if (x0 >= x1) return;
    fill_span_fast(&s_fb[(size_t)y * (size_t)s_w + (size_t)x0], (size_t)(x1 - x0), color);
    mark_dirty(x0, y, x1 - x0, 1);
}

void p4_gfx_vline(int x, int y, int h, uint16_t color)
{
    if (!s_fb || x < 0 || x >= (int)s_w || h <= 0) return;
    int y0 = y < 0 ? 0 : y;
    int y1 = y + h; if (y1 > (int)s_h) y1 = s_h;
    if (y0 >= y1) return;
    uint16_t *p = &s_fb[(size_t)y0 * (size_t)s_w + (size_t)x];
    const size_t stride = (size_t)s_w;
    for (int yy = y0; yy < y1; yy++) {
        *p = color;
        p += stride;
    }
    mark_dirty(x, y0, 1, y1 - y0);
}

void p4_gfx_line(int x0, int y0, int x1, int y1, uint16_t color)
{
    if (!s_fb) return;
    int dx = x1 > x0 ? (x1 - x0) : (x0 - x1);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int minx = x0 < x1 ? x0 : x1, maxx = x0 > x1 ? x0 : x1;
    int miny = y0 < y1 ? y0 : y1, maxy = y0 > y1 ? y0 : y1;
    while (1) {
        if (x0 >= 0 && y0 >= 0 && x0 < (int)s_w && y0 < (int)s_h) {
            s_fb[(size_t)y0 * (size_t)s_w + (size_t)x0] = color;
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
    mark_dirty(minx, miny, maxx - minx + 1, maxy - miny + 1);
}

void p4_gfx_fill_rect(int x, int y, int w, int h, uint16_t color)
{
    if (!s_fb || w <= 0 || h <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w; if (x1 > (int)s_w) x1 = s_w;
    int y1 = y + h; if (y1 > (int)s_h) y1 = s_h;
    if (x0 >= x1 || y0 >= y1) return;
    size_t span = (size_t)(x1 - x0);
    for (int yy = y0; yy < y1; yy++) {
        fill_span_fast(&s_fb[(size_t)yy * (size_t)s_w + (size_t)x0], span, color);
    }
    mark_dirty(x0, y0, x1 - x0, y1 - y0);
}

void p4_gfx_rect(int x, int y, int w, int h, uint16_t color)
{
    if (!s_fb || w <= 0 || h <= 0) return;
    p4_gfx_hline(x, y, w, color);
    p4_gfx_hline(x, y + h - 1, w, color);
    p4_gfx_vline(x, y, h, color);
    p4_gfx_vline(x + w - 1, y, h, color);
}

/* Minimal 5x7 uppercase/digit/symbol bitmap font (ASCII 32..95) */
static const uint8_t s_font5x7[64][5] = {
    {0x00,0x00,0x00,0x00,0x00},{0x00,0x00,0x5F,0x00,0x00},{0x00,0x07,0x00,0x07,0x00},{0x14,0x7F,0x14,0x7F,0x14},
    {0x24,0x2A,0x7F,0x2A,0x12},{0x23,0x13,0x08,0x64,0x62},{0x36,0x49,0x55,0x22,0x50},{0x00,0x05,0x03,0x00,0x00},
    {0x00,0x1C,0x22,0x41,0x00},{0x00,0x41,0x22,0x1C,0x00},{0x14,0x08,0x3E,0x08,0x14},{0x08,0x08,0x3E,0x08,0x08},
    {0x00,0x50,0x30,0x00,0x00},{0x08,0x08,0x08,0x08,0x08},{0x00,0x60,0x60,0x00,0x00},{0x20,0x10,0x08,0x04,0x02},
    {0x3E,0x51,0x49,0x45,0x3E},{0x00,0x42,0x7F,0x40,0x00},{0x42,0x61,0x51,0x49,0x46},{0x21,0x41,0x45,0x4B,0x31},
    {0x18,0x14,0x12,0x7F,0x10},{0x27,0x45,0x45,0x45,0x39},{0x3C,0x4A,0x49,0x49,0x30},{0x01,0x71,0x09,0x05,0x03},
    {0x36,0x49,0x49,0x49,0x36},{0x06,0x49,0x49,0x29,0x1E},{0x00,0x36,0x36,0x00,0x00},{0x00,0x56,0x36,0x00,0x00},
    {0x08,0x14,0x22,0x41,0x00},{0x14,0x14,0x14,0x14,0x14},{0x00,0x41,0x22,0x14,0x08},{0x02,0x01,0x51,0x09,0x06},
    {0x32,0x49,0x79,0x41,0x3E},{0x7E,0x11,0x11,0x11,0x7E},{0x7F,0x49,0x49,0x49,0x36},{0x3E,0x41,0x41,0x41,0x22},
    {0x7F,0x41,0x41,0x22,0x1C},{0x7F,0x49,0x49,0x49,0x41},{0x7F,0x09,0x09,0x09,0x01},{0x3E,0x41,0x49,0x49,0x7A},
    {0x7F,0x08,0x08,0x08,0x7F},{0x00,0x41,0x7F,0x41,0x00},{0x20,0x40,0x41,0x3F,0x01},{0x7F,0x08,0x14,0x22,0x41},
    {0x7F,0x40,0x40,0x40,0x40},{0x7F,0x02,0x0C,0x02,0x7F},{0x7F,0x04,0x08,0x10,0x7F},{0x3E,0x41,0x41,0x41,0x3E},
    {0x7F,0x09,0x09,0x09,0x06},{0x3E,0x41,0x51,0x21,0x5E},{0x7F,0x09,0x19,0x29,0x46},{0x46,0x49,0x49,0x49,0x31},
    {0x01,0x01,0x7F,0x01,0x01},{0x3F,0x40,0x40,0x40,0x3F},{0x1F,0x20,0x40,0x20,0x1F},{0x3F,0x40,0x38,0x40,0x3F},
    {0x63,0x14,0x08,0x14,0x63},{0x07,0x08,0x70,0x08,0x07},{0x61,0x51,0x49,0x45,0x43},{0x00,0x7F,0x41,0x41,0x00},
    {0x02,0x04,0x08,0x10,0x20},{0x00,0x41,0x41,0x7F,0x00},{0x04,0x02,0x01,0x02,0x04},{0x40,0x40,0x40,0x40,0x40},
};

static inline void put_px_raw(int x, int y, uint16_t col, uint8_t alpha)
{
    if (x < 0 || y < 0 || x >= (int)s_w || y >= (int)s_h) return;
    size_t idx = (size_t)y * (size_t)s_w + (size_t)x;
    if (alpha >= 250) {
        s_fb[idx] = col;
    } else if (alpha > 4) {
        s_fb[idx] = p4_gfx_blend565(col, s_fb[idx], alpha);
    }
}

static inline void hline_raw(int x, int y, int w, uint16_t col)
{
    if (y < 0 || y >= (int)s_h || w <= 0) return;
    int x0 = x < 0 ? 0 : x;
    int x1 = x + w; if (x1 > (int)s_w) x1 = s_w;
    if (x0 < x1) fill_span_fast(&s_fb[(size_t)y * (size_t)s_w + (size_t)x0], (size_t)(x1 - x0), col);
}

static void draw_text_impl(int x, int y, const char *str, uint16_t fg, uint16_t bg, int scale, bool opaque)
{
    if (!s_fb || !str || scale < 1) return;
    int cx = x;
    const int w_max = (int)s_w;
    const int h_max = (int)s_h;
    while (*str) {
        char ch = *str++;
        if (ch >= 'a' && ch <= 'z') ch -= 32;
        if (ch < 32 || ch > 95) ch = '?';
        const uint8_t *glyph = s_font5x7[ch - 32];
        if (cx + 6 * scale > 0 && cx < w_max) {
            for (int row = 0; row < 7; row++) {
                uint8_t mask = (uint8_t)(1u << row);
                int py0 = y + row * scale;
                for (int sy = 0; sy < scale; sy++) {
                    int py = py0 + sy;
                    if (py < 0 || py >= h_max) continue;
                    uint16_t *dst = &s_fb[(size_t)py * (size_t)s_w];
                    for (int col = 0; col < 5; col++) {
                        bool on = (glyph[col] & mask) != 0;
                        if (!on && !opaque) continue;
                        uint16_t c = on ? fg : bg;
                        int px0 = cx + col * scale;
                        for (int sx = 0; sx < scale; sx++) {
                            int px = px0 + sx;
                            if (px >= 0 && px < w_max) dst[px] = c;
                        }
                    }
                    if (opaque) {
                        int px0 = cx + 5 * scale;
                        for (int sx = 0; sx < scale; sx++) {
                            int px = px0 + sx;
                            if (px >= 0 && px < w_max) dst[px] = bg;
                        }
                    }
                }
            }
        }
        cx += 6 * scale;
    }
    if (cx > x) {
        mark_dirty(x, y, cx - x, 7 * scale);
    }
}

void p4_gfx_text(int x, int y, const char *str, uint16_t fg, uint16_t bg, int scale)
{
    draw_text_impl(x, y, str, fg, bg, scale, true);
}

void p4_gfx_text_trans(int x, int y, const char *str, uint16_t fg, int scale)
{
    draw_text_impl(x, y, str, fg, 0, scale, false);
}

void p4_gfx_circle(int cx, int cy, int r, uint16_t color)
{
    if (!s_fb || r < 0) return;
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        put_px_raw(cx + x, cy + y, color, 255);
        put_px_raw(cx + y, cy + x, color, 255);
        put_px_raw(cx - y, cy + x, color, 255);
        put_px_raw(cx - x, cy + y, color, 255);
        put_px_raw(cx - x, cy - y, color, 255);
        put_px_raw(cx - y, cy - x, color, 255);
        put_px_raw(cx + y, cy - x, color, 255);
        put_px_raw(cx + x, cy - y, color, 255);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
    mark_dirty(cx - r, cy - r, 2 * r + 1, 2 * r + 1);
}

void p4_gfx_fill_circle(int cx, int cy, int r, uint16_t color)
{
    if (!s_fb || r < 0) return;
    int x = r, y = 0, err = 1 - r;
    while (x >= y) {
        hline_raw(cx - x, cy + y, 2 * x + 1, color);
        hline_raw(cx - x, cy - y, 2 * x + 1, color);
        hline_raw(cx - y, cy + x, 2 * y + 1, color);
        hline_raw(cx - y, cy - x, 2 * y + 1, color);
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
    mark_dirty(cx - r, cy - r, 2 * r + 1, 2 * r + 1);
}

void p4_gfx_round_rect(int x, int y, int w, int h, int r, uint16_t color)
{
    if (!s_fb || w <= 0 || h <= 0) return;
    if (r < 0) r = 0;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    hline_raw(x + r, y, w - 2 * r, color);
    hline_raw(x + r, y + h - 1, w - 2 * r, color);
    for (int yy = y + r; yy < y + h - r; yy++) {
        put_px_raw(x, yy, color, 255);
        put_px_raw(x + w - 1, yy, color, 255);
    }
    int px = r, py = 0, err = 1 - r;
    int lx = x + r, rx = x + w - 1 - r;
    int ty = y + r, by = y + h - 1 - r;
    while (px >= py) {
        put_px_raw(lx - px, ty - py, color, 255); put_px_raw(lx - py, ty - px, color, 255);
        put_px_raw(rx + px, ty - py, color, 255); put_px_raw(rx + py, ty - px, color, 255);
        put_px_raw(lx - px, by + py, color, 255); put_px_raw(lx - py, by + px, color, 255);
        put_px_raw(rx + px, by + py, color, 255); put_px_raw(rx + py, by + px, color, 255);
        py++;
        if (err < 0) err += 2 * py + 1;
        else { px--; err += 2 * (py - px) + 1; }
    }
    mark_dirty(x, y, w, h);
}

void p4_gfx_fill_round_rect(int x, int y, int w, int h, int r, uint16_t color)
{
    if (!s_fb || w <= 0 || h <= 0) return;
    if (r <= 0) { p4_gfx_fill_rect(x, y, w, h, color); return; }
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    for (int yy = y + r; yy < y + h - r; yy++) {
        hline_raw(x, yy, w, color);
    }
    int px = r, py = 0, err = 1 - r;
    int lx = x + r, rx = x + w - 1 - r;
    int ty = y + r, by = y + h - 1 - r;
    while (px >= py) {
        hline_raw(lx - px, ty - py, (rx + px) - (lx - px) + 1, color);
        hline_raw(lx - px, by + py, (rx + px) - (lx - px) + 1, color);
        hline_raw(lx - py, ty - px, (rx + py) - (lx - py) + 1, color);
        hline_raw(lx - py, by + px, (rx + py) - (lx - py) + 1, color);
        py++;
        if (err < 0) err += 2 * py + 1;
        else { px--; err += 2 * (py - px) + 1; }
    }
    mark_dirty(x, y, w, h);
}

static void thick_seg_raw(int x0, int y0, int x1, int y1, int r, uint16_t color, uint8_t alpha)
{
    int dx = x1 > x0 ? (x1 - x0) : (x0 - x1);
    int sx = x0 < x1 ? 1 : -1;
    int dy = -(y1 > y0 ? (y1 - y0) : (y0 - y1));
    int sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    int r2 = r * r + 1;
    while (1) {
        for (int oy = -r; oy <= r; oy++) {
            for (int ox = -r; ox <= r; ox++) {
                if (ox * ox + oy * oy <= r2) {
                    put_px_raw(x0 + ox, y0 + oy, color, alpha);
                }
            }
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void p4_gfx_thick_line(int x0, int y0, int x1, int y1, int thick, uint16_t color, uint8_t alpha)
{
    if (!s_fb || thick < 1) return;
    int r = thick / 2;
    thick_seg_raw(x0, y0, x1, y1, r, color, alpha);
    int minx = (x0 < x1 ? x0 : x1) - r, maxx = (x0 > x1 ? x0 : x1) + r;
    int miny = (y0 < y1 ? y0 : y1) - r, maxy = (y0 > y1 ? y0 : y1) + r;
    mark_dirty(minx, miny, maxx - minx + 1, maxy - miny + 1);
}

void p4_gfx_bezier_quad(int x0, int y0, int cx, int cy, int x1, int y1,
                        int thick, uint16_t color, uint8_t alpha)
{
    if (!s_fb || thick < 1) return;
    int r = thick / 2;
    const int SEGS = 14;
    int px = x0, py = y0;
    int minx = x0, maxx = x0, miny = y0, maxy = y0;
    for (int s = 1; s <= SEGS; s++) {
        float t = (float)s / (float)SEGS;
        float it = 1.0f - t;
        int nx = (int)(it * it * (float)x0 + 2.0f * it * t * (float)cx + t * t * (float)x1);
        int ny = (int)(it * it * (float)y0 + 2.0f * it * t * (float)cy + t * t * (float)y1);
        thick_seg_raw(px, py, nx, ny, r, color, alpha);
        if (nx < minx) minx = nx;
        if (nx > maxx) maxx = nx;
        if (ny < miny) miny = ny;
        if (ny > maxy) maxy = ny;
        px = nx; py = ny;
    }
    mark_dirty(minx - r, miny - r, (maxx - minx) + 2 * r + 1, (maxy - miny) + 2 * r + 1);
}
