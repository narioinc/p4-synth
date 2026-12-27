#include "p4synth/p4_display_sinks.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_touch.h"
#include "es8311_codec.h"

#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_mipi_dsi.h"
#include "driver/ppa.h"
#include "esp_ldo_regulator.h"
#include "esp_cache.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "p4_disp_sink";

/* ============================================================================
 * Generic esp_lcd_panel_handle_t Physical Display Sink
 * ============================================================================ */
typedef struct {
    esp_lcd_panel_handle_t panel;
    int offset_x;
    int offset_y;
    uint16_t panel_w;
    uint16_t panel_h;
} esp_lcd_sink_ctx_t;

static void esp_lcd_flush_rect(void *vctx, int x, int y, int w, int h, const uint16_t *rgb565)
{
    esp_lcd_sink_ctx_t *c = (esp_lcd_sink_ctx_t *)vctx;
    if (!c || !c->panel || w <= 0 || h <= 0) return;

    int x0 = c->offset_x + x;
    int y0 = c->offset_y + y;
    int x1 = x0 + w;
    int y1 = y0 + h;
    if (x0 < 0 || y0 < 0 || x1 > (int)c->panel_w || y1 > (int)c->panel_h) {
        return;
    }
    esp_lcd_panel_draw_bitmap(c->panel, x0, y0, x1, y1, rgb565);
}

esp_err_t p4_display_attach_esp_lcd_panel(const char *name,
                                          esp_lcd_panel_handle_t panel,
                                          uint16_t panel_w,
                                          uint16_t panel_h,
                                          int offset_x,
                                          int offset_y)
{
    if (!panel) return ESP_ERR_INVALID_ARG;
    if (p4_display_get_mode() == P4_DISPLAY_MODE_VIRTUAL) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    esp_lcd_sink_ctx_t *ctx = (esp_lcd_sink_ctx_t *)calloc(1, sizeof(esp_lcd_sink_ctx_t));
    if (!ctx) return ESP_ERR_NO_MEM;
    ctx->panel = panel;
    ctx->panel_w = panel_w ? panel_w : p4_display_width();
    ctx->panel_h = panel_h ? panel_h : p4_display_height();
    ctx->offset_x = offset_x;
    ctx->offset_y = offset_y;

    p4_display_sink_t sink = {
        .name = name ? name : "esp_lcd",
        .width = ctx->panel_w,
        .height = ctx->panel_h,
        .is_physical = true,
        .ctx = ctx,
        .flush_rect = esp_lcd_flush_rect,
    };
    esp_err_t err = p4_display_register_sink(&sink);
    if (err != ESP_OK) {
        free(ctx);
        return err;
    }
    ESP_LOGI(TAG, "Attached physical esp_lcd sink '%s' (%ux%u, offset=%d,%d)",
             sink.name, sink.width, sink.height, offset_x, offset_y);
    return ESP_OK;
}

/* ============================================================================
 * Waveshare 7-inch DSI LCD Type A (7-DSI-TOUCH-A)
 *   - Panel:     ILI9881C 720x1280 IPS, 2-lane MIPI-DSI @ 1000 Mbps
 *   - Power/BL:  Shared I2C0 (GPIO 7/8) companion MCU @ 0x45 (regs 0x85/0x86/0x96)
 *   - Touch:     Goodix GT9271 / GT911 on shared I2C0 @ 0x5D (fallback 0x14)
 *   - Viewport:  90-deg landscape rotation + 3x pixel-perfect upscale (720x720
 *                centered inside 1280x720 landscape) straight into DPI PSRAM FB!
 * ============================================================================ */
#define WS_7DSI_H_RES       720
#define WS_7DSI_V_RES       1280
#define WS_7DSI_MCU_ADDR    0x45
#define WS_7DSI_GT_ADDR_A   0x5D
#define WS_7DSI_GT_ADDR_B   0x14
#define WS_7DSI_SCALE       3
#define WS_7DSI_V_OFF       ((WS_7DSI_V_RES - (240 * WS_7DSI_SCALE)) / 2) /* 280 px */

static i2c_master_dev_handle_t s_dsi_mcu_dev = NULL;
static i2c_master_dev_handle_t s_gt_touch_dev = NULL;
static uint16_t *s_dsi_fb = NULL;
static ppa_client_handle_t s_ppa_srm = NULL;
static bool s_dsi_attached = false;

static esp_err_t dsi_mcu_write_reg(uint8_t reg, uint8_t val)
{
    if (!s_dsi_mcu_dev) return ESP_ERR_INVALID_STATE;
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(s_dsi_mcu_dev, buf, sizeof(buf), 50);
}

esp_err_t p4_display_set_backlight(uint8_t pct)
{
    if (!s_dsi_mcu_dev) return ESP_ERR_INVALID_STATE;
    if (pct > 100) pct = 100;
    uint8_t duty = (uint8_t)(((uint32_t)pct * 255u) / 100u);
    /* Waveshare 7-DSI-TOUCH-A backlight PWM register is 0x96 on I2C 0x45 */
    return dsi_mcu_write_reg(0x96, duty);
}

void p4_display_prepare_reboot(void)
{
    if (!s_dsi_mcu_dev) return;
    /* 1. Turn backlight OFF immediately so the panel never flashes blue when DPI DMA halts */
    dsi_mcu_write_reg(0x96, 0x00);
    /* 2. Blank PSRAM DPI framebuffer to black */
    if (s_dsi_fb) {
        size_t total_px = (size_t)WS_7DSI_H_RES * (size_t)WS_7DSI_V_RES;
        memset(s_dsi_fb, 0, total_px * sizeof(uint16_t));
        esp_cache_msync(s_dsi_fb, total_px * sizeof(uint16_t), ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    }
    /* 3. Assert ILI9881C hardware reset LOW via companion MCU so next boot starts from clean POR state */
    dsi_mcu_write_reg(0x95, 0x11);
    vTaskDelay(pdMS_TO_TICKS(25));
}

bool p4_display_probe_waveshare_7dsi(void)
{
    i2c_master_bus_handle_t bus = p4_board_get_i2c_bus();
    if (!bus) return false;
    if (i2c_master_probe(bus, WS_7DSI_MCU_ADDR, 25) == ESP_OK) {
        return true;
    }
    return false;
}

/* Blit dirty rect into 720x1280 portrait DPI framebuffer:
 *  - Native 1280x720 Layer 1 framebuffer: 1:1 zero-scaling landscape transpose (full 7" screen!)
 *  - Legacy 240x240 FM-1 framebuffer: centered 3x integer upscale (720x720) */
static void waveshare_7dsi_flush_rect(void *vctx, int x, int y, int w, int h, const uint16_t *rgb565)
{
    (void)vctx;
    if (!s_dsi_fb || !rgb565 || w <= 0 || h <= 0) return;

    const int fb_w = (int)p4_display_width();
    const int fb_h = (int)p4_display_height();
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w; if (x1 > fb_w) x1 = fb_w;
    int y1 = y + h; if (y1 > fb_h) y1 = fb_h;
    if (x0 >= x1 || y0 >= y1) return;

    if (fb_w == WS_7DSI_V_RES && fb_h == WS_7DSI_H_RES) {
        /* Hardware ESP32-P4 PPA-SRM 270-deg CCW (=90-deg CW) DMA offload for large dirty rects */
        if (s_ppa_srm && ((x1 - x0) * (y1 - y0) >= 4096)) {
            /* Sync ONLY the dirty row span [y0..y1) instead of the entire 1.84 MB framebuffer! */
            uintptr_t src_addr = (uintptr_t)&rgb565[(size_t)y0 * (size_t)fb_w];
            size_t src_len = (size_t)(y1 - y0) * (size_t)fb_w * sizeof(uint16_t);
            uintptr_t src_aligned = src_addr & ~63u;
            size_t src_aligned_len = ((src_addr - src_aligned) + src_len + 63u) & ~63u;
            esp_cache_msync((void *)src_aligned, src_aligned_len, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
            ppa_srm_oper_config_t srm = {
                .in = {
                    .buffer = rgb565,
                    .pic_w = (uint32_t)fb_w,
                    .pic_h = (uint32_t)fb_h,
                    .block_w = (uint32_t)(x1 - x0),
                    .block_h = (uint32_t)(y1 - y0),
                    .block_offset_x = (uint32_t)x0,
                    .block_offset_y = (uint32_t)y0,
                    .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
                },
                .out = {
                    .buffer = s_dsi_fb,
                    .buffer_size = (uint32_t)((size_t)WS_7DSI_H_RES * (size_t)WS_7DSI_V_RES * sizeof(uint16_t)),
                    .pic_w = WS_7DSI_H_RES,
                    .pic_h = WS_7DSI_V_RES,
                    .block_offset_x = (uint32_t)(WS_7DSI_H_RES - y1),
                    .block_offset_y = (uint32_t)x0,
                    .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
                },
                .rotation_angle = PPA_SRM_ROTATION_ANGLE_270,
                .scale_x = 1.0f,
                .scale_y = 1.0f,
                .rgb_swap = false,
                .byte_swap = false,
                .mode = PPA_TRANS_MODE_BLOCKING,
            };
            if (ppa_do_scale_rotate_mirror(s_ppa_srm, &srm) == ESP_OK) {
                return;
            }
        }

        /* 1:1 Native 1280x720 landscape -> 720x1280 portrait (px = 719 - sy, py = sx)
         * 16x16 cache-tiled transpose keeps PSRAM writes burst-aligned and < 2 ms/frame */
        const int TILE = 16;
        for (int tx = x0; tx < x1; tx += TILE) {
            int tx_end = tx + TILE; if (tx_end > x1) tx_end = x1;
            for (int ty = y0; ty < y1; ty += TILE) {
                int ty_end = ty + TILE; if (ty_end > y1) ty_end = y1;
                for (int sx = tx; sx < tx_end; sx++) {
                    uint16_t *dst_row = &s_dsi_fb[(size_t)sx * WS_7DSI_H_RES];
                    for (int sy = ty; sy < ty_end; sy++) {
                        dst_row[(WS_7DSI_H_RES - 1) - sy] = rgb565[(size_t)sy * (size_t)fb_w + (size_t)sx];
                    }
                }
            }
        }
        uintptr_t addr = (uintptr_t)&s_dsi_fb[(size_t)x0 * WS_7DSI_H_RES];
        size_t len = (size_t)(x1 - x0) * WS_7DSI_H_RES * sizeof(uint16_t);
        uintptr_t aligned = addr & ~63u;
        size_t aligned_len = ((addr - aligned) + len + 63u) & ~63u;
        esp_cache_msync((void *)aligned, aligned_len, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
        return;
    }

    /* Legacy 240x240 (Layer 2 FM-1): Hardware PPA-SRM 3x scale + 90-deg CW rotate offload */
    if (s_ppa_srm && fb_w == 240 && fb_h == 240 && ((x1 - x0) * (y1 - y0) >= 2048)) {
        size_t in_bytes = (size_t)fb_w * (size_t)fb_h * sizeof(uint16_t);
        esp_cache_msync((void *)rgb565, (in_bytes + 63u) & ~63u, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
        ppa_srm_oper_config_t srm = {
            .in = {
                .buffer = rgb565,
                .pic_w = (uint32_t)fb_w,
                .pic_h = (uint32_t)fb_h,
                .block_w = (uint32_t)(x1 - x0),
                .block_h = (uint32_t)(y1 - y0),
                .block_offset_x = (uint32_t)x0,
                .block_offset_y = (uint32_t)y0,
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
            },
            .out = {
                .buffer = s_dsi_fb,
                .buffer_size = (uint32_t)((size_t)WS_7DSI_H_RES * (size_t)WS_7DSI_V_RES * sizeof(uint16_t)),
                .pic_w = WS_7DSI_H_RES,
                .pic_h = WS_7DSI_V_RES,
                .block_offset_x = (uint32_t)(WS_7DSI_H_RES - y1 * WS_7DSI_SCALE),
                .block_offset_y = (uint32_t)(WS_7DSI_V_OFF + x0 * WS_7DSI_SCALE),
                .srm_cm = PPA_SRM_COLOR_MODE_RGB565,
            },
            .rotation_angle = PPA_SRM_ROTATION_ANGLE_270,
            .scale_x = (float)WS_7DSI_SCALE,
            .scale_y = (float)WS_7DSI_SCALE,
            .rgb_swap = false,
            .byte_swap = false,
            .mode = PPA_TRANS_MODE_BLOCKING,
        };
        if (ppa_do_scale_rotate_mirror(s_ppa_srm, &srm) == ESP_OK) {
            return;
        }
    }

    /* Legacy 240x240 (Layer 2 FM-1): centered 3x integer upscale (720x720) */
    for (int sx = x0; sx < x1; sx++) {
        int py_base = WS_7DSI_V_OFF + sx * WS_7DSI_SCALE;
        for (int sy = y0; sy < y1; sy++) {
            uint16_t c = rgb565[sy * fb_w + sx];
            int px_base = (WS_7DSI_H_RES - WS_7DSI_SCALE) - sy * WS_7DSI_SCALE;
            for (int dy = 0; dy < WS_7DSI_SCALE; dy++) {
                uint16_t *dst = &s_dsi_fb[(size_t)(py_base + dy) * WS_7DSI_H_RES + (size_t)px_base];
                dst[0] = c;
                dst[1] = c;
                dst[2] = c;
            }
        }
    }

    size_t row_start = (size_t)(WS_7DSI_V_OFF + x0 * WS_7DSI_SCALE);
    size_t row_count = (size_t)((x1 - x0) * WS_7DSI_SCALE);
    uintptr_t addr = (uintptr_t)&s_dsi_fb[row_start * WS_7DSI_H_RES];
    size_t len = row_count * WS_7DSI_H_RES * sizeof(uint16_t);
    uintptr_t aligned = addr & ~63u;
    size_t aligned_len = ((addr - aligned) + len + 63u) & ~63u;
    esp_cache_msync((void *)aligned, aligned_len, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
}

/* Built-in Goodix GT9271 / GT911 multi-touch poller -> Layer 1 p4_touch (native 1:1 1280x720!) */
static p4_touch_raw_point_t s_gt_cached_pts[P4_TOUCH_MAX_POINTS];
static size_t               s_gt_cached_count = 0;
static int64_t              s_gt_last_scan_us = 0;
static uint16_t             s_gt_x_max = WS_7DSI_H_RES;
static uint16_t             s_gt_y_max = WS_7DSI_V_RES;

static size_t gt9x_touch_poll(p4_touch_raw_point_t *out_pts, size_t max_pts, void *ctx)
{
    (void)ctx;
    if (!s_gt_touch_dev || !out_pts || max_pts == 0) return 0;

    int64_t now_us = esp_timer_get_time();
    uint8_t reg[2] = { 0x81, 0x4E };
    uint8_t status = 0;
    if (i2c_master_transmit_receive(s_gt_touch_dev, reg, 2, &status, 1, 15) != ESP_OK) {
        return 0;
    }
    if ((status & 0x80u) == 0) {
        /* Hold last valid points between 60 Hz hardware scans to prevent false lift-ups during drags */
        if (s_gt_cached_count > 0 && (now_us - s_gt_last_scan_us) < 60000LL) {
            size_t n = s_gt_cached_count < max_pts ? s_gt_cached_count : max_pts;
            memcpy(out_pts, s_gt_cached_pts, n * sizeof(p4_touch_raw_point_t));
            return n;
        }
        s_gt_cached_count = 0;
        return 0;
    }

    uint8_t count = status & 0x0Fu;
    if (count > P4_TOUCH_MAX_POINTS) count = P4_TOUCH_MAX_POINTS;
    if (count > max_pts) count = (uint8_t)max_pts;

    size_t emitted = 0;
    bool was_empty = (s_gt_cached_count == 0);
    if (count > 0) {
        /* Goodix GT9271/GT911 Point 1 starts at 0x814F:
         * [0]=TrackID, [1..2]=X(LE), [3..4]=Y(LE), [5..6]=Size(LE), [7]=Rsvd
         * Supports up to P4_TOUCH_MAX_POINTS (10 on GT9271 = 80 bytes). */
        uint8_t pt_reg[2] = { 0x81, 0x4F };
        uint8_t raw[P4_TOUCH_MAX_POINTS * 8u];
        if (i2c_master_transmit_receive(s_gt_touch_dev, pt_reg, 2, raw, (size_t)count * 8u, 20) == ESP_OK) {
            const int scr_w = (int)p4_display_width();
            const int scr_h = (int)p4_display_height();
            for (uint8_t i = 0; i < count; i++) {
                const uint8_t *p = &raw[i * 8u];
                uint8_t track_id = p[0] & 0x0Fu;
                uint16_t px = (uint16_t)p[1] | ((uint16_t)p[2] << 8); /* Portrait X: 0..719 */
                uint16_t py = (uint16_t)p[3] | ((uint16_t)p[4] << 8); /* Portrait Y: 0..1279 */

                /* Exact 1:1 inverse of landscape transpose (px = 719 - sy, py = sx) — ZERO scaling! */
                int sx = (s_gt_x_max > s_gt_y_max) ? (int)px : (int)py;
                int sy = (s_gt_x_max > s_gt_y_max) ? (int)py : ((WS_7DSI_H_RES - 1) - (int)px);
                if (was_empty && i == 0) {
                    ESP_LOGI(TAG, "GT9x touch raw=(%u,%u) -> native=(%d,%d) [%dx%d]",
                             px, py, sx, sy, scr_w, scr_h);
                }
                if (sx < 0) sx = 0;
                if (sx >= scr_w) sx = scr_w - 1;
                if (sy < 0) sy = 0;
                if (sy >= scr_h) sy = scr_h - 1;
                out_pts[emitted++] = (p4_touch_raw_point_t){
                    .id = track_id < P4_TOUCH_MAX_POINTS ? track_id : i,
                    .raw_x = (uint16_t)sx,
                    .raw_y = (uint16_t)sy,
                    .pressure = 4095,
                    .pressed = true,
                };
            }
        }
    }

    /* Clear GT9x buffer status register 0x814E = 0 */
    uint8_t clr[3] = { 0x81, 0x4E, 0x00 };
    i2c_master_transmit(s_gt_touch_dev, clr, 3, 15);

    s_gt_last_scan_us = now_us;
    s_gt_cached_count = emitted;
    if (emitted > 0) {
        memcpy(s_gt_cached_pts, out_pts, emitted * sizeof(p4_touch_raw_point_t));
    }
    return emitted;
}

typedef struct {
    uint8_t cmd;
    uint8_t len;
    uint8_t data[4];
    uint16_t delay_ms;
} dsi_init_cmd_t;

/* Complete Waveshare 7-DSI-TOUCH-A (ILI9881C 720x1280 2-lane) vendor init table */
static const dsi_init_cmd_t k_ili9881c_init[] = {
    /* CMD_Page 3: GIP timing & STV/CKV mapping */
    { 0xFF, 3, { 0x98, 0x81, 0x03 }, 0 },
    { 0x01, 1, { 0x00 }, 0 }, { 0x02, 1, { 0x00 }, 0 }, { 0x03, 1, { 0x73 }, 0 },
    { 0x04, 1, { 0x00 }, 0 }, { 0x05, 1, { 0x00 }, 0 }, { 0x06, 1, { 0x0A }, 0 },
    { 0x07, 1, { 0x00 }, 0 }, { 0x08, 1, { 0x00 }, 0 }, { 0x09, 1, { 0x61 }, 0 },
    { 0x0A, 1, { 0x00 }, 0 }, { 0x0B, 1, { 0x00 }, 0 }, { 0x0C, 1, { 0x01 }, 0 },
    { 0x0D, 1, { 0x00 }, 0 }, { 0x0E, 1, { 0x00 }, 0 }, { 0x0F, 1, { 0x61 }, 0 },
    { 0x10, 1, { 0x61 }, 0 }, { 0x11, 1, { 0x00 }, 0 }, { 0x12, 1, { 0x00 }, 0 },
    { 0x13, 1, { 0x00 }, 0 }, { 0x14, 1, { 0x00 }, 0 }, { 0x15, 1, { 0x00 }, 0 },
    { 0x16, 1, { 0x00 }, 0 }, { 0x17, 1, { 0x00 }, 0 }, { 0x18, 1, { 0x00 }, 0 },
    { 0x19, 1, { 0x00 }, 0 }, { 0x1A, 1, { 0x00 }, 0 }, { 0x1B, 1, { 0x00 }, 0 },
    { 0x1C, 1, { 0x00 }, 0 }, { 0x1D, 1, { 0x00 }, 0 }, { 0x1E, 1, { 0x40 }, 0 },
    { 0x1F, 1, { 0x80 }, 0 }, { 0x20, 1, { 0x06 }, 0 }, { 0x21, 1, { 0x01 }, 0 },
    { 0x22, 1, { 0x00 }, 0 }, { 0x23, 1, { 0x00 }, 0 }, { 0x24, 1, { 0x00 }, 0 },
    { 0x25, 1, { 0x00 }, 0 }, { 0x26, 1, { 0x00 }, 0 }, { 0x27, 1, { 0x00 }, 0 },
    { 0x28, 1, { 0x33 }, 0 }, { 0x29, 1, { 0x03 }, 0 }, { 0x2A, 1, { 0x00 }, 0 },
    { 0x2B, 1, { 0x00 }, 0 }, { 0x2C, 1, { 0x00 }, 0 }, { 0x2D, 1, { 0x00 }, 0 },
    { 0x2E, 1, { 0x00 }, 0 }, { 0x2F, 1, { 0x00 }, 0 }, { 0x30, 1, { 0x00 }, 0 },
    { 0x31, 1, { 0x00 }, 0 }, { 0x32, 1, { 0x00 }, 0 }, { 0x33, 1, { 0x00 }, 0 },
    { 0x34, 1, { 0x04 }, 0 }, { 0x35, 1, { 0x00 }, 0 }, { 0x36, 1, { 0x00 }, 0 },
    { 0x37, 1, { 0x00 }, 0 }, { 0x38, 1, { 0x3C }, 0 }, { 0x39, 1, { 0x00 }, 0 },
    { 0x3A, 1, { 0x00 }, 0 }, { 0x3B, 1, { 0x00 }, 0 }, { 0x3C, 1, { 0x00 }, 0 },
    { 0x3D, 1, { 0x00 }, 0 }, { 0x3E, 1, { 0x00 }, 0 }, { 0x3F, 1, { 0x00 }, 0 },
    { 0x40, 1, { 0x00 }, 0 }, { 0x41, 1, { 0x00 }, 0 }, { 0x42, 1, { 0x00 }, 0 },
    { 0x43, 1, { 0x00 }, 0 }, { 0x44, 1, { 0x00 }, 0 },
    { 0x50, 1, { 0x10 }, 0 }, { 0x51, 1, { 0x32 }, 0 }, { 0x52, 1, { 0x54 }, 0 },
    { 0x53, 1, { 0x76 }, 0 }, { 0x54, 1, { 0x98 }, 0 }, { 0x55, 1, { 0xBA }, 0 },
    { 0x56, 1, { 0x10 }, 0 }, { 0x57, 1, { 0x32 }, 0 }, { 0x58, 1, { 0x54 }, 0 },
    { 0x59, 1, { 0x76 }, 0 }, { 0x5A, 1, { 0x98 }, 0 }, { 0x5B, 1, { 0xBA }, 0 },
    { 0x5C, 1, { 0xDC }, 0 }, { 0x5D, 1, { 0xFE }, 0 }, { 0x5E, 1, { 0x00 }, 0 },
    { 0x5F, 1, { 0x0E }, 0 }, { 0x60, 1, { 0x0F }, 0 }, { 0x61, 1, { 0x0C }, 0 },
    { 0x62, 1, { 0x0D }, 0 }, { 0x63, 1, { 0x06 }, 0 }, { 0x64, 1, { 0x07 }, 0 },
    { 0x65, 1, { 0x02 }, 0 }, { 0x66, 1, { 0x02 }, 0 }, { 0x67, 1, { 0x02 }, 0 },
    { 0x68, 1, { 0x02 }, 0 }, { 0x69, 1, { 0x01 }, 0 }, { 0x6A, 1, { 0x00 }, 0 },
    { 0x6B, 1, { 0x02 }, 0 }, { 0x6C, 1, { 0x15 }, 0 }, { 0x6D, 1, { 0x14 }, 0 },
    { 0x6E, 1, { 0x02 }, 0 }, { 0x6F, 1, { 0x02 }, 0 }, { 0x70, 1, { 0x02 }, 0 },
    { 0x71, 1, { 0x02 }, 0 }, { 0x72, 1, { 0x02 }, 0 }, { 0x73, 1, { 0x02 }, 0 },
    { 0x74, 1, { 0x02 }, 0 }, { 0x75, 1, { 0x0E }, 0 }, { 0x76, 1, { 0x0F }, 0 },
    { 0x77, 1, { 0x0C }, 0 }, { 0x78, 1, { 0x0D }, 0 }, { 0x79, 1, { 0x06 }, 0 },
    { 0x7A, 1, { 0x07 }, 0 }, { 0x7B, 1, { 0x02 }, 0 }, { 0x7C, 1, { 0x02 }, 0 },
    { 0x7D, 1, { 0x02 }, 0 }, { 0x7E, 1, { 0x02 }, 0 }, { 0x7F, 1, { 0x01 }, 0 },
    { 0x80, 1, { 0x00 }, 0 }, { 0x81, 1, { 0x02 }, 0 }, { 0x82, 1, { 0x14 }, 0 },
    { 0x83, 1, { 0x15 }, 0 }, { 0x84, 1, { 0x02 }, 0 }, { 0x85, 1, { 0x02 }, 0 },
    { 0x86, 1, { 0x02 }, 0 }, { 0x87, 1, { 0x02 }, 0 }, { 0x88, 1, { 0x02 }, 0 },
    { 0x89, 1, { 0x02 }, 0 }, { 0x8A, 1, { 0x02 }, 0 },

    /* CMD_Page 4: Power & analog bias */
    { 0xFF, 3, { 0x98, 0x81, 0x04 }, 0 },
    { 0x38, 1, { 0x01 }, 0 }, { 0x39, 1, { 0x00 }, 0 }, { 0x6C, 1, { 0x15 }, 0 },
    { 0x6E, 1, { 0x2A }, 0 }, { 0x6F, 1, { 0x33 }, 0 }, { 0x3A, 1, { 0x94 }, 0 },
    { 0x8D, 1, { 0x14 }, 0 }, { 0x87, 1, { 0xBA }, 0 }, { 0x26, 1, { 0x76 }, 0 },
    { 0xB2, 1, { 0xD1 }, 0 }, { 0xB5, 1, { 0x06 }, 0 }, { 0x3B, 1, { 0x98 }, 0 },

    /* CMD_Page 1: Resolution, VCOM, positive & negative gamma curves */
    { 0xFF, 3, { 0x98, 0x81, 0x01 }, 0 },
    { 0x22, 1, { 0x0A }, 0 }, { 0x31, 1, { 0x00 }, 0 }, { 0x53, 1, { 0x71 }, 0 },
    { 0x55, 1, { 0x8F }, 0 }, { 0x40, 1, { 0x33 }, 0 }, { 0x50, 1, { 0x96 }, 0 },
    { 0x51, 1, { 0x96 }, 0 }, { 0x60, 1, { 0x23 }, 0 },
    { 0xA0, 1, { 0x08 }, 0 }, { 0xA1, 1, { 0x1D }, 0 }, { 0xA2, 1, { 0x2A }, 0 },
    { 0xA3, 1, { 0x10 }, 0 }, { 0xA4, 1, { 0x15 }, 0 }, { 0xA5, 1, { 0x28 }, 0 },
    { 0xA6, 1, { 0x1C }, 0 }, { 0xA7, 1, { 0x1D }, 0 }, { 0xA8, 1, { 0x7E }, 0 },
    { 0xA9, 1, { 0x1D }, 0 }, { 0xAA, 1, { 0x29 }, 0 }, { 0xAB, 1, { 0x6B }, 0 },
    { 0xAC, 1, { 0x1A }, 0 }, { 0xAD, 1, { 0x18 }, 0 }, { 0xAE, 1, { 0x4B }, 0 },
    { 0xAF, 1, { 0x20 }, 0 }, { 0xB0, 1, { 0x27 }, 0 }, { 0xB1, 1, { 0x50 }, 0 },
    { 0xB2, 1, { 0x64 }, 0 }, { 0xB3, 1, { 0x39 }, 0 },
    { 0xC0, 1, { 0x08 }, 0 }, { 0xC1, 1, { 0x1D }, 0 }, { 0xC2, 1, { 0x2A }, 0 },
    { 0xC3, 1, { 0x10 }, 0 }, { 0xC4, 1, { 0x15 }, 0 }, { 0xC5, 1, { 0x28 }, 0 },
    { 0xC6, 1, { 0x1C }, 0 }, { 0xC7, 1, { 0x1D }, 0 }, { 0xC8, 1, { 0x7E }, 0 },
    { 0xC9, 1, { 0x1D }, 0 }, { 0xCA, 1, { 0x29 }, 0 }, { 0xCB, 1, { 0x6B }, 0 },
    { 0xCC, 1, { 0x1A }, 0 }, { 0xCD, 1, { 0x18 }, 0 }, { 0xCE, 1, { 0x4B }, 0 },
    { 0xCF, 1, { 0x20 }, 0 }, { 0xD0, 1, { 0x27 }, 0 }, { 0xD1, 1, { 0x50 }, 0 },
    { 0xD2, 1, { 0x64 }, 0 }, { 0xD3, 1, { 0x39 }, 0 },

    /* CMD_Page 0: Pixel format (RGB888 on DSI wire), MADCTL, TE, Sleep Out, Display On */
    { 0xFF, 3, { 0x98, 0x81, 0x00 }, 0 },
    { 0x3A, 1, { 0x77 }, 0 },
    { 0x36, 1, { 0x00 }, 0 },
    { 0x35, 1, { 0x00 }, 0 },
    { 0x11, 0, { 0 }, 150 },
    { 0x29, 0, { 0 }, 20 },
};

esp_err_t p4_display_attach_waveshare_7dsi(void)
{
    if (s_dsi_attached) return ESP_OK;
    if (p4_display_get_mode() == P4_DISPLAY_MODE_VIRTUAL) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    i2c_master_bus_handle_t bus = p4_board_get_i2c_bus();
    if (!bus) return ESP_ERR_INVALID_STATE;

    if (i2c_master_probe(bus, WS_7DSI_MCU_ADDR, 25) != ESP_OK) {
        return ESP_ERR_NOT_FOUND;
    }

    ESP_LOGI(TAG, "Detected Waveshare 7-DSI-TOUCH-A companion MCU on I2C0 @ 0x%02X", WS_7DSI_MCU_ADDR);

    if (!s_dsi_mcu_dev) {
        i2c_device_config_t mcu_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = WS_7DSI_MCU_ADDR,
            .scl_speed_hz = 100000,
        };
        ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &mcu_cfg, &s_dsi_mcu_dev));
    }

    /* Official Waveshare 0x45 panel power & hardware reset sequence before MIPI-DSI init.
     * Keep backlight OFF during init and hold 0x95=0x11 LOW for 25 ms so soft-reboots / OTA
     * switches always cleanly reset the ILI9881C out of any prior HS Video Mode! */
    dsi_mcu_write_reg(0x96, 0x00);
    dsi_mcu_write_reg(0x95, 0x11);
    vTaskDelay(pdMS_TO_TICKS(25));
    dsi_mcu_write_reg(0x95, 0x17);
    vTaskDelay(pdMS_TO_TICKS(120));

    /* Power up ESP32-P4 internal MIPI-DSI PHY LDO (Channel 3 @ 2500 mV) */
    esp_ldo_channel_handle_t ldo_mipi = NULL;
    esp_ldo_channel_config_t ldo_cfg = {
        .chan_id = 3,
        .voltage_mv = 2500,
    };
    esp_err_t err = esp_ldo_acquire_channel(&ldo_cfg, &ldo_mipi);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "MIPI-DSI LDO ch3 acquire failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Initialize 2-lane MIPI-DSI host bus @ 1000 Mbps */
    esp_lcd_dsi_bus_handle_t dsi_bus = NULL;
    esp_lcd_dsi_bus_config_t bus_cfg = {
        .bus_id = 0,
        .num_data_lanes = 2,
        .phy_clk_src = MIPI_DSI_PHY_PLLREF_CLK_SRC_DEFAULT,
        .lane_bit_rate_mbps = 1000.0f,
    };
    err = esp_lcd_new_dsi_bus(&bus_cfg, &dsi_bus);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_dsi_bus failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Open MIPI-DBI command channel & configure ILI9881C before enabling DPI video stream */
    esp_lcd_panel_io_handle_t dbi_io = NULL;
    esp_lcd_dbi_io_config_t dbi_cfg = {
        .virtual_channel = 0,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
    };
    err = esp_lcd_new_panel_io_dbi(dsi_bus, &dbi_cfg, &dbi_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_io_dbi failed: %s", esp_err_to_name(err));
        return err;
    }

    /* Software reset */
    esp_lcd_panel_io_tx_param(dbi_io, 0x01, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(20));

    /* Switch to CMD_Page 1: read panel ID and set 2-lane MIPI-DSI mode (0xB7 = 0x03) */
    const uint8_t page1[3] = { 0x98, 0x81, 0x01 };
    const uint8_t page0[3] = { 0x98, 0x81, 0x00 };
    uint8_t id1 = 0, id2 = 0, id3 = 0;
    esp_lcd_panel_io_tx_param(dbi_io, 0xFF, page1, 3);
    esp_lcd_panel_io_rx_param(dbi_io, 0x00, &id1, 1);
    esp_lcd_panel_io_rx_param(dbi_io, 0x01, &id2, 1);
    esp_lcd_panel_io_rx_param(dbi_io, 0x02, &id3, 1);
    ESP_LOGI(TAG, "ILI9881C panel ID: 0x%02X 0x%02X 0x%02X", id1, id2, id3);

    const uint8_t two_lane = 0x03; /* ILI9881C_DSI_2_LANE */
    esp_lcd_panel_io_tx_param(dbi_io, 0xB7, &two_lane, 1);

    /* Back to Page 0, Sleep Out, MADCTL=RGB, COLMOD=RGB888 */
    esp_lcd_panel_io_tx_param(dbi_io, 0xFF, page0, 3);
    esp_lcd_panel_io_tx_param(dbi_io, 0x11, NULL, 0);
    vTaskDelay(pdMS_TO_TICKS(120));
    const uint8_t madctl = 0x00;
    const uint8_t colmod = 0x77;
    esp_lcd_panel_io_tx_param(dbi_io, 0x36, &madctl, 1);
    esp_lcd_panel_io_tx_param(dbi_io, 0x3A, &colmod, 1);

    /* Send complete Waveshare ILI9881C vendor init sequence */
    for (size_t i = 0; i < sizeof(k_ili9881c_init) / sizeof(k_ili9881c_init[0]); i++) {
        const dsi_init_cmd_t *c = &k_ili9881c_init[i];
        esp_lcd_panel_io_tx_param(dbi_io, c->cmd, c->len ? c->data : NULL, c->len);
        if (c->delay_ms) vTaskDelay(pdMS_TO_TICKS(c->delay_ms));
    }

    /* Create 720x1280 DPI video panel with exact Waveshare 60 Hz timings.
     * PSRAM framebuffer is RGB565 (16-bit, half PSRAM bandwidth); DSI bridge outputs RGB888 to ILI9881C. */
    esp_lcd_panel_handle_t dpi_panel = NULL;
    esp_lcd_dpi_panel_config_t dpi_cfg = {
        .virtual_channel = 0,
        .dpi_clk_src = MIPI_DSI_DPI_CLK_SRC_DEFAULT,
        .dpi_clock_freq_mhz = 80.0f,
        .in_color_format = LCD_COLOR_FMT_RGB565,
        .out_color_format = LCD_COLOR_FMT_RGB888,
        .num_fbs = 1,
        .video_timing = {
            .h_size = WS_7DSI_H_RES,
            .v_size = WS_7DSI_V_RES,
            .hsync_back_porch = 239,
            .hsync_pulse_width = 50,
            .hsync_front_porch = 33,
            .vsync_back_porch = 20,
            .vsync_pulse_width = 30,
            .vsync_front_porch = 2,
        },
    };
    err = esp_lcd_new_panel_dpi(dsi_bus, &dpi_cfg, &dpi_panel);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_lcd_new_panel_dpi failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_ERROR_CHECK(esp_lcd_panel_init(dpi_panel));

    void *fb0 = NULL;
    ESP_ERROR_CHECK(esp_lcd_dpi_panel_get_frame_buffer(dpi_panel, 1, &fb0));
    s_dsi_fb = (uint16_t *)fb0;
    if (s_dsi_fb) {
        /* Clear full 720x1280 screen to deep synth obsidian */
        uint16_t bg = p4_rgb565(6, 10, 20);
        size_t total_px = (size_t)WS_7DSI_H_RES * (size_t)WS_7DSI_V_RES;
        for (size_t i = 0; i < total_px; i++) s_dsi_fb[i] = bg;
        esp_cache_msync(s_dsi_fb, total_px * sizeof(uint16_t), ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    }

    p4_display_set_backlight(90);

    /* Register ESP32-P4 Hardware PPA SRM client for zero-CPU 90-deg rotate + 3x FM-1 scaling */
    if (!s_ppa_srm) {
        ppa_client_config_t ppa_cfg = {
            .oper_type = PPA_OPERATION_SRM,
            .max_pending_trans_num = 1,
            .data_burst_length = PPA_DATA_BURST_LENGTH_128,
        };
        if (ppa_register_client(&ppa_cfg, &s_ppa_srm) == ESP_OK) {
            ESP_LOGI(TAG, "ESP32-P4 Hardware PPA-SRM 2D accelerator enabled for 7\" DSI");
        }
    }

    /* Probe & attach Goodix GT9271 / GT911 touch ONLY for native Layer 1 HD displays (> 240 px);
     * legacy 240x240 FM-1 ported firmwares do not use touch. */
    if (p4_display_width() > 240) {
        uint8_t gt_addr = 0;
        if (i2c_master_probe(bus, WS_7DSI_GT_ADDR_A, 25) == ESP_OK) gt_addr = WS_7DSI_GT_ADDR_A;
        else if (i2c_master_probe(bus, WS_7DSI_GT_ADDR_B, 25) == ESP_OK) gt_addr = WS_7DSI_GT_ADDR_B;
        if (gt_addr != 0) {
            i2c_device_config_t gt_cfg = {
                .dev_addr_length = I2C_ADDR_BIT_LEN_7,
                .device_address = gt_addr,
                .scl_speed_hz = 400000,
            };
            if (i2c_master_bus_add_device(bus, &gt_cfg, &s_gt_touch_dev) == ESP_OK) {
                uint8_t info_reg[2] = { 0x81, 0x40 };
                uint8_t info[10] = { 0 };
                if (i2c_master_transmit_receive(s_gt_touch_dev, info_reg, 2, info, sizeof(info), 30) == ESP_OK) {
                    uint16_t xmax = (uint16_t)info[6] | ((uint16_t)info[7] << 8);
                    uint16_t ymax = (uint16_t)info[8] | ((uint16_t)info[9] << 8);
                    if (xmax >= 240 && ymax >= 240) {
                        s_gt_x_max = xmax;
                        s_gt_y_max = ymax;
                    }
                    ESP_LOGI(TAG, "Goodix touch IC '%.4s' native max=(%u,%u) @ 0x%02X",
                             (const char *)info, s_gt_x_max, s_gt_y_max, gt_addr);
                }
                uint16_t sw = p4_display_width();
                uint16_t sh = p4_display_height();
                p4_touch_source_desc_t tsrc = {
                    .name = "waveshare_7dsi_gt9x",
                    .type = P4_TOUCH_SRC_I2C_CAP,
                    .poll_ms = 8,
                    .poll_fn = gt9x_touch_poll,
                    .user_ctx = NULL,
                    .use_calib = true,
                    .calib = {
                        .raw_x_min = 0, .raw_x_max = sw,
                        .raw_y_min = 0, .raw_y_max = sh,
                        .screen_w = sw, .screen_h = sh,
                    },
                };
                p4_touch_register_source(&tsrc);
                p4_touch_start_poller();
                ESP_LOGI(TAG, "Waveshare 7-DSI-TOUCH-A 1:1 native touch (%ux%u, GT9271/GT911 @ 0x%02X) active",
                         sw, sh, gt_addr);
            }
        }
    }

    p4_display_sink_t sink = {
        .name = "waveshare_7dsi_a",
        .width = WS_7DSI_V_RES,  /* 1280 landscape */
        .height = WS_7DSI_H_RES, /* 720 landscape */
        .is_physical = true,
        .ctx = dpi_panel,
        .flush_rect = waveshare_7dsi_flush_rect,
    };
    err = p4_display_register_sink(&sink);
    if (err == ESP_OK) {
        s_dsi_attached = true;
    }
    return err;
}

/* ============================================================================
 * Physical SPI ST7789 240x240 RGB565 Display Sink
 * ============================================================================ */
esp_err_t p4_display_attach_st7789(const p4_st7789_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    if (p4_display_get_mode() == P4_DISPLAY_MODE_VIRTUAL) {
        return ESP_ERR_NOT_SUPPORTED;
    }

    uint16_t w = cfg->width ? cfg->width : 240;
    uint16_t h = cfg->height ? cfg->height : 240;
    uint32_t pclk = cfg->pclk_hz ? cfg->pclk_hz : (40 * 1000 * 1000);

    spi_bus_config_t buscfg = {
        .sclk_io_num = cfg->gpio_sclk,
        .mosi_io_num = cfg->gpio_mosi,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = w * 40 * sizeof(uint16_t),
    };
    esp_err_t err = spi_bus_initialize((spi_host_device_t)cfg->spi_host, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = cfg->gpio_dc,
        .cs_gpio_num = cfg->gpio_cs,
        .pclk_hz = pclk,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 8,
    };
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)cfg->spi_host, &io_config, &io_handle);
    if (err != ESP_OK) return err;

    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = cfg->gpio_rst,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    err = esp_lcd_new_panel_st7789(io_handle, &panel_config, &panel);
    if (err != ESP_OK) return err;

    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    esp_lcd_panel_invert_color(panel, cfg->invert_colors);
    esp_lcd_panel_swap_xy(panel, cfg->swap_xy);
    esp_lcd_panel_mirror(panel, cfg->mirror_x, cfg->mirror_y);
    esp_lcd_panel_disp_on_off(panel, true);

    if (cfg->gpio_bl >= 0) {
        gpio_config_t bl_cfg = {
            .pin_bit_mask = (1ULL << cfg->gpio_bl),
            .mode = GPIO_MODE_OUTPUT,
        };
        gpio_config(&bl_cfg);
        gpio_set_level((gpio_num_t)cfg->gpio_bl, 1);
    }

    return p4_display_attach_esp_lcd_panel("st7789_spi", panel, w, h, 0, 0);
}
