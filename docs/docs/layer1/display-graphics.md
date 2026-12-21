---
sidebar_position: 7
title: Display & 2D Graphics (p4_display.h)
---

# Pluggable Display HAL & 2D Graphics (`p4_display.h`)

`p4_display` manages a **240×240 RGB565 framebuffer allocated in 32 MB PSRAM** (`115.2 KB`), tracks minimal dirty bounding rectangles, provides fast 2D drawing primitives, and fans out updates to up to **4 simultaneous `p4_display_sink_t` outputs** (browser Virtual Display today + optional physical MIPI-DSI or SPI ST7789 displays later).

---

## Color Helper & Sink Interface

### `p4_rgb565()`
```c
static inline uint16_t p4_rgb565(uint8_t r, uint8_t g, uint8_t b);
```
Packs 8-bit RGB (`0..255`) into native little-endian RGB565.

### `p4_display_sink_t`
```c
typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    void *ctx;
    void (*flush_rect)(void *ctx, int x, int y, int w, int h, const uint16_t *rgb565);
} p4_display_sink_t;
```
Implement this struct and pass it to `p4_display_register_sink()` to attach any physical display (SPI ST7789, MIPI-DSI IPS, OLED). Note that `p4_sdio_link_start()` automatically registers the `"virtual_web_c6"` sink.

---

## Function Reference

### Framebuffer Management
```c
esp_err_t p4_display_init(uint16_t width, uint16_t height);
esp_err_t p4_display_register_sink(const p4_display_sink_t *sink);
uint16_t *p4_display_fb(void);
uint16_t  p4_display_width(void);
uint16_t  p4_display_height(void);
void      p4_display_blit_rect(int x, int y, int w, int h, const uint16_t *rgb565);
void      p4_display_flush(bool force_full);
```
- `p4_display_init()` allocates `width × height × 2` bytes in `MALLOC_CAP_SPIRAM` (preserving internal DMA SRAM for USB-MIDI and SDIO).
- `p4_display_blit_rect()` copies a rectangular RGB565 tile into `(x, y)` and expands the dirty bounding box.
- `p4_display_flush(false)` invokes every registered sink's `flush_rect()` only if pixels changed since the last flush.

### 2D Drawing Primitives
```c
void p4_gfx_clear(uint16_t color);
void p4_gfx_pixel(int x, int y, uint16_t color);
void p4_gfx_hline(int x, int y, int w, uint16_t color);
void p4_gfx_vline(int x, int y, int h, uint16_t color);
void p4_gfx_line(int x0, int y0, int x1, int y1, uint16_t color);
void p4_gfx_fill_rect(int x, int y, int w, int h, uint16_t color);
void p4_gfx_rect(int x, int y, int w, int h, uint16_t color);
void p4_gfx_text(int x, int y, const char *str, uint16_t fg, uint16_t bg, int scale);
```
- `p4_gfx_line()` uses integer Bresenham rasterization — ideal for live oscilloscopes, ADSR envelopes, and filter curves (used heavily in `P4-NOVA`).
- `p4_gfx_text()` renders the built-in 5×7 bitmap font at any integer `scale >= 1`.

---

## Performance Tip for Virtual Display Streaming

When writing custom UIs for `http://p4-synth.local`:
- **Only clear the full background when switching pages** (`if (page != prev_page) p4_gfx_fill_rect(...)`).
- On periodic refreshes, redraw only changing widgets (meters, oscilloscope box, playhead). `p4_sdio_link` hashes each 8-row band with FNV-1a and transmits **0 bytes** for unchanged bands!

---

## Physical Display Sinks (`p4_display_sinks.h`)

**Header**: `sdk/layer1/include/p4synth/p4_display_sinks.h`  
**Source**: `sdk/layer1/display/p4_display_sinks.c`

Attach a physical hardware screen while continuing to mirror the browser Virtual Display simultaneously:

| Function | Description |
| :--- | :--- |
| `esp_err_t p4_display_attach_st7789(const p4_st7789_config_t *cfg)` | Initializes an SPI ST7789 240×240 IPS LCD via `esp_lcd_panel_io_spi` and registers it as a Layer 1 sink. |
| `esp_err_t p4_display_attach_esp_lcd_panel(const char *name, esp_lcd_panel_handle_t panel, uint16_t panel_w, uint16_t panel_h, int offset_x, int offset_y)` | Wraps **any** initialized `esp_lcd_panel_handle_t` (including official **Waveshare 4"/5"/7" MIPI-DSI IPS displays**) as a Layer 1 display sink with optional viewport centering. |

