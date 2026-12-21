#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define P4_DISPLAY_DEFAULT_W 240
#define P4_DISPLAY_DEFAULT_H 240

static inline uint16_t p4_rgb565(uint8_t r, uint8_t g, uint8_t b)
{
    return (uint16_t)(((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3));
}

/**
 * @brief Pluggable display sink (Virtual Display over SDIO/WebSocket, or future MIPI-DSI / SPI).
 *        Multiple sinks can be registered simultaneously for hardware + virtual mirroring.
 */
typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    void *ctx;
    void (*flush_rect)(void *ctx, int x, int y, int w, int h, const uint16_t *rgb565);
} p4_display_sink_t;

esp_err_t p4_display_init(uint16_t width, uint16_t height);
esp_err_t p4_display_register_sink(const p4_display_sink_t *sink);

/**
 * @brief Direct framebuffer access (width * height RGB565 pixels).
 */
uint16_t *p4_display_fb(void);
uint16_t p4_display_width(void);
uint16_t p4_display_height(void);

/**
 * @brief Blit a rectangular RGB565 region into the framebuffer and mark it dirty.
 */
void p4_display_blit_rect(int x, int y, int w, int h, const uint16_t *rgb565);

/**
 * @brief Flush dirty region (or full frame if force_full=true) to all registered sinks.
 */
void p4_display_flush(bool force_full);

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
