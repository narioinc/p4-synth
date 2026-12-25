#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4synth.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_display.h
 * @brief RGB565 Framebuffer, Dirty-Band Tracker, Mutually Exclusive Physical/Virtual Sinks & 2D GFX.
 *
 * Drives either the attached Waveshare 7" MIPI-DSI panel (1280x720) OR the WebUI
 * Virtual Display (never both simultaneously) with 64-byte cache-aligned framebuffers.
 */

#define P4_DISPLAY_DEFAULT_W 240
#define P4_DISPLAY_DEFAULT_H 240

static inline uint16_t p4_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3));
}

/**
 * @brief Pluggable display sink (Physical MIPI-DSI/SPI OR WebUI Virtual Display).
 *        Physical and Virtual display sinks are strictly mutually exclusive:
 *        when a physical display is active, WebSocket Virtual Display streaming stops
 *        while WebUI knobs, switches, telemetry, and OTA remain fully active.
 */
typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    bool is_physical;
    void *ctx;
    void (*flush_rect)(void *ctx, int x, int y, int w, int h, const uint16_t *rgb565);
} p4_display_sink_t;

void p4_display_set_mode(p4_display_mode_t mode);
p4_display_mode_t p4_display_get_mode(void);
bool p4_display_is_physical_active(void);
bool p4_display_is_virtual_active(void);

esp_err_t p4_display_init(uint16_t width, uint16_t height);
/**
 * @brief Initialize Layer 1 display at the attached physical panel's native landscape
 *        resolution (e.g. 1280x720 on Waveshare 7-DSI-TOUCH-A) with 1:1 native touch,
 *        or fall back to (virtual_w x virtual_h) when using WebUI Virtual Display.
 *        Recommended for all native Layer 1 synth firmwares.
 */
esp_err_t p4_display_init_native(uint16_t virtual_w, uint16_t virtual_h);
esp_err_t p4_display_register_sink(const p4_display_sink_t *sink);

/**
 * @brief Draw framebuffer (UI renders here lock-free) and frozen TX snapshot framebuffer.
 */
uint16_t *p4_display_fb(void);
const uint16_t *p4_display_tx_fb(void);
uint16_t p4_display_width(void);
uint16_t p4_display_height(void);

/**
 * @brief Per-band horizontal dirty bounds (x0, x1) for an 8-row band; returns false if clean.
 */
bool p4_display_take_band_dirty(int band_idx, uint16_t *out_x0, uint16_t *out_x1);

/**
 * @brief Blit a rectangular RGB565 region into the draw framebuffer and mark it dirty.
 */
void p4_display_blit_rect(int x, int y, int w, int h, const uint16_t *rgb565);

/**
 * @brief Commit draw framebuffer -> double-buffered TX snapshot and notify active sink.
 *        Call at end-of-frame for tear-free 30 FPS Virtual Display or 60 Hz DSI output.
 */
void p4_display_flush(bool force_full);
static inline void p4_display_present(void) { p4_display_flush(false); }

/* Fast 2D RGB565 drawing helpers */
void p4_gfx_clear(uint16_t color);
void p4_gfx_pixel(int x, int y, uint16_t color);
void p4_gfx_hline(int x, int y, int w, uint16_t color);
void p4_gfx_vline(int x, int y, int h, uint16_t color);
void p4_gfx_line(int x0, int y0, int x1, int y1, uint16_t color);
void p4_gfx_fill_rect(int x, int y, int w, int h, uint16_t color);
void p4_gfx_rect(int x, int y, int w, int h, uint16_t color);
void p4_gfx_text(int x, int y, const char *str, uint16_t fg, uint16_t bg, int scale);

#ifdef __cplusplus
}
#endif
