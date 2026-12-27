---
sidebar_position: 7
title: Display & 2D Graphics (p4_display.h)
---

# Pluggable Display & 2D Graphics (`p4_display.h` & `p4_display_sinks.h`)

**Headers**: [`p4_display.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_display.h) • [`p4_display_sinks.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_display_sinks.h)  
**Sources**: [`p4_display.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/display/p4_display.c) • [`p4_display_sinks.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/display/p4_display_sinks.c)

`p4_display.h` manages an RGB565 framebuffer in 32 MB PSRAM (`240 × 240 × 2 = 115,200` bytes), tracks a bounding dirty rectangle across drawing calls, and fans out flushed rectangles to **all registered display sinks simultaneously** — so a browser Virtual Display over SDIO and a physical SPI ST7789 or Waveshare MIPI-DSI IPS screen mirror each other automatically.

---

## Color Format Math (`p4_rgb565`)

```c
static inline uint16_t p4_rgb565(uint8_t r, uint8_t g, uint8_t b);
```

| Parameter | Type & Range | Mathematical / Logical Need |
| :--- | :--- | :--- |
| `r`, `g`, `b` | `uint8_t` (`0..255`) | Quantizes 24-bit RGB888 to 16-bit RGB565 (`5` bits R, `6` bits G because human vision has highest luminance sensitivity in green, `5` bits B): `((r & 0xF8) << 8) \| ((g & 0xFC) << 3) \| (b >> 3)`. Halves memory bandwidth over SDIO/SPI compared to RGB888. |

---

## Function-Level API Reference (`p4_display.h`)

### `p4_display_init()`
```c
esp_err_t p4_display_init(uint16_t width, uint16_t height);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `width` / `height` | `uint16_t` (default `240`, `240`) | Allocates `width * height * sizeof(uint16_t)` in 32 MB PSRAM (falling back to internal RAM if unavailable) so internal DMA SRAM stays free for USB-MIDI and SDIO. |

---

### `p4_display_register_sink()`
```c
esp_err_t p4_display_register_sink(const p4_display_sink_t *sink);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `sink` | `const p4_display_sink_t *` | Registers a `flush_rect(ctx, x, y, w, h, rgb565)` callback (up to 4 concurrent sinks: e.g., `virtual_web_c6` + `st7789_spi` or `mipi_dsi`). |

---

### `p4_display_blit_rect()` & `p4_display_flush()`
```c
void p4_display_blit_rect(int x, int y, int w, int h, const uint16_t *rgb565);
void p4_display_flush(bool force_full);
```

| Parameter | Type & Range | Logical / Performance Need |
| :--- | :--- | :--- |
| `x`, `y`, `w`, `h` | `int` (clipped to `[0..width-1]`, `[0..height-1]`) | Target sub-rectangle in pixels. Clipped safely so out-of-bounds blits never corrupt PSRAM. |
| `rgb565` | `const uint16_t *` | Tightly packed `w * h` RGB565 little-endian pixel array copied row-by-row into the framebuffer while expanding the dirty bounding box. |
| `force_full` | `bool` | When `false`, only flushes the accumulated dirty bounding box (zero work if nothing changed); when `true`, pushes the entire `width × height` frame (used when a new browser WebSocket connects). |

---

### 2D Drawing Primitives
| Function | Parameters & Logical Need |
| :--- | :--- |
| `p4_gfx_clear(uint16_t color)` | Fills the entire framebuffer with `color` and marks the full screen dirty. Call only on page switches to maximize FNV-1a band-diff compression over SDIO. |
| `p4_gfx_pixel(int x, int y, uint16_t color)` | Bounds-checked single-pixel write; updates dirty rect. |
| `p4_gfx_hline(int x, int y, int w, uint16_t color)` | Fast horizontal span fill (1-pixel tall). |
| `p4_gfx_vline(int x, int y, int h, uint16_t color)` | Fast vertical column fill (ideal for waveform bars and spectrum analyzers). |
| `p4_gfx_line(int x0, int y0, int x1, int y1, uint16_t color)` | Integer **Bresenham** line rasterizer (zero floating-point division) for oscilloscopes, ADSR envelopes, and filter curves. |
| `p4_gfx_fill_rect(int x, int y, int w, int h, uint16_t color)` | Clipped filled rectangle for panels, meters, and step pads. |
| `p4_gfx_rect(int x, int y, int w, int h, uint16_t color)` | 1-pixel hollow border composed of 2 `hline` + 2 `vline` calls. |
| `p4_gfx_text(int x, int y, const char *str, uint16_t fg, uint16_t bg, int scale)` | Renders ASCII strings using the built-in 5×7 bitmap font magnified by integer `scale >= 1` with opaque `bg` fill (eliminates flicker without clearing the entire screen). |

---

## Physical Display Sinks (`p4_display_sinks.h`)

### `p4_display_attach_st7789()`
```c
esp_err_t p4_display_attach_st7789(const p4_st7789_config_t *cfg);
```

| Field in `cfg` | Type & Range | Hardware / Logical Need |
| :--- | :--- | :--- |
| `spi_host` | `int` (`SPI2_HOST`) | ESP32-P4 GP-SPI peripheral host used for DMA pixel transfers. |
| `gpio_sclk`, `gpio_mosi`, `gpio_cs`, `gpio_dc`, `gpio_rst`, `gpio_bl` | `int` (`-1` if unused) | Physical SPI and backlight pins; `max_transfer_sz` is sized for 40 scanlines of DMA burst transfer. |
| `pclk_hz` | `uint32_t` (default `40 MHz`) | SPI pixel clock; `40 MHz` transfers a full 240×240 RGB565 frame (`921.6 Kbit`) in **23 ms** (>40 FPS). |
| `invert_colors`, `swap_xy`, `mirror_x`, `mirror_y` | `bool` | Matches IPS panel color inversion and mechanical enclosure orientation. |

### `p4_display_attach_esp_lcd_panel()`
```c
esp_err_t p4_display_attach_esp_lcd_panel(
    const char *name,
    esp_lcd_panel_handle_t panel,
    uint16_t panel_w, uint16_t panel_h,
    int offset_x, int offset_y
);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `name` | `const char *` | Human-readable sink identifier for logs (e.g. `"waveshare_dsi_7in"`). |
| `panel` | `esp_lcd_panel_handle_t` | Any already-initialized ESP-IDF `esp_lcd` panel (MIPI-DSI, RGB, SPI, or I80). |
| `panel_w`, `panel_h` | `uint16_t` | Physical resolution of the attached panel (e.g. `800×480` or `1024×600`) used for bounds checking. |
| `offset_x`, `offset_y` | `int` | Top-left pixel offset to center or position the 240×240 synth viewport on larger MIPI-DSI screens. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_display_init()` / `init_native()` | Core 0 startup (**PSRAM**) | Native `1280×720` RGB565 uses **`1.84 MB` PSRAM per framebuffer** (plus DSI DMA double-buffer). On `240×240` virtual display, it uses `115 KB` PSRAM. | Call `p4_display_init_native()` once at boot; never allocate a second full-screen `1280×720` scratch copy in internal SRAM (will immediately OOM). |
| `p4_gfx_clear()` / `fill_rect()` / `text()` / `line()` | **Core 0 UI only** | Writing `1.84 MB` to PSRAM on every frame at `60 Hz` (`110 MB/s`) competes with Core 1 PSRAM sample reads and DSI refresh DMA! | **Never call `p4_gfx_clear()` every frame!** Use retained dirty-widget redrawing (only clear on page switch, repaint static pages when values change, refresh oscilloscopes/meters at `20–30 Hz`). Keep `p4_gfx_text()` strings within ASCII `32..95` (avoid `|`). |
| `p4_display_flush()` / `present()` | Core 0 UI only | Triggers `esp_cache_msync()` + DSI/SPI transfer (or PackBits RLE diffing on Virtual Display). Calling `force_full = true` repeatedly saturates Wi-Fi/SDIO. | Always pass `force_full = false` during normal rendering; cap UI loop to `30 Hz` (`vTaskDelay(pdMS_TO_TICKS(33))`). |
| `p4_display_attach_st7789()` / `attach_esp_lcd_panel()` | Core 0 startup | SPI transfers share DMA channels; `p4_display_prepare_reboot()` MUST be called before `esp_restart()` (handled automatically by `p4_ota_reboot()`) to prevent ILI9881C blue-screen lockups on soft reboot. | Always reboot via `p4_ota_reboot()`, never raw `esp_restart()`. |
