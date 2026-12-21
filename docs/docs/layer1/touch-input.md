---
sidebar_position: 11
title: Touch Input (p4_touch.h)
---

# Touch Input Subsystem (`p4_touch.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_touch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_touch.h)  
**Source**: [`sdk/layer1/input/p4_touch.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/input/p4_touch.c)

`p4_touch.h` provides a **protocol-agnostic, multi-touch input layer** for P4-1 Synth firmware. Developers manage their own low-level hardware driver — whether an **I2C capacitive touch controller** (such as **GT911 / FT5x06** on official Waveshare 4"/5"/7" MIPI-DSI IPS displays), an **SPI resistive controller** (XPT2046), custom capacitive pads, or **browser Virtual Display pointer taps** over SDIO — and receive clean, calibrated `p4_touch_event_t` events at the SDK level.

---

## Architecture

```text
  +----------------------------+   +------------------------+   +-------------------------+
  | I2C Capacitive (GT911/FT5) |   | SPI Resistive / Custom |   | Browser Virtual Display |
  | (Waveshare DSI IPS Touch)  |   | (Developer C Driver)   |   | (Pointer/Touch -> SDIO) |
  +-------------+--------------+   +-----------+------------+   +------------+------------+
                |  p4_touch_register_source()  |  p4_touch_inject_raw()      |  p4_touch_inject_point()
                +------------------------------+-----------------------------+
                                               v
                      +-------------------------------------------------+
                      |  Layer 1 p4_touch Engine (Core 0)               |
                      |  • Raw -> Screen Calibration & Rotation         |
                      |  • 5-Point Multi-Touch Contact Tracking         |
                      |  • Move Threshold, Tap & Long-Press Detection   |
                      +------------------------+------------------------+
                                               |
                        +----------------------+----------------------+
                        v                                             v
          p4_touch_add_listener(cb)                         p4_touch_poll_event(&ev)
```

---

## Key Data Structures

### `p4_touch_event_type_t`
| Value | Meaning |
| :--- | :--- |
| `P4_TOUCH_DOWN` | New finger or pointer contact detected |
| `P4_TOUCH_MOVE` | Active pointer moved by at least `move_threshold_px` |
| `P4_TOUCH_UP` | Pointer released |
| `P4_TOUCH_TAP` | Quick press + release within `tap_max_ms` and `tap_slop_px` |
| `P4_TOUCH_LONG_PRESS` | Stationary hold for at least `long_press_ms` |
| `P4_TOUCH_CANCEL` | Contact cancelled |

### `p4_touch_event_t`
```c
typedef struct {
    p4_touch_event_type_t  type;
    p4_touch_source_type_t source;        /* CUSTOM, I2C_CAP, SPI_RES, WEBUI */
    uint8_t  pointer_id;                  /* Multi-touch slot 0..4 */
    int16_t  x, y;                        /* Calibrated screen coordinates */
    int16_t  dx, dy;                      /* Movement delta since previous event */
    int16_t  start_x, start_y;            /* Initial contact coordinates */
    float    pressure;                    /* Normalized 0.0 .. 1.0 */
    uint32_t timestamp_ms;                /* Monotonic ms timestamp */
} p4_touch_event_t;
```

### `p4_touch_raw_point_t` & `p4_touch_calibration_t`
Hardware drivers report raw samples using `p4_touch_raw_point_t` (`id`, `raw_x`, `raw_y`, `pressure`, `pressed`). Layer 1 maps raw ranges to logical screen dimensions (`screen_w`, `screen_h`) with optional `swap_xy`, `invert_x`, and `invert_y`.

---

## Function-Level API Reference

### Lifecycle & Configuration
| Function | Description |
| :--- | :--- |
| `esp_err_t p4_touch_init(const p4_touch_config_t *cfg)` | Initializes the touch subsystem (`NULL` uses `P4_TOUCH_CONFIG_DEFAULT()`: `240x240`, `280ms` tap, `600ms` long press, `2px` move threshold). |
| `void p4_touch_set_calibration(const p4_touch_calibration_t *cal)` | Sets global raw-to-screen calibration & rotation. |

### Sourcing Touch Events (Driver Side)
| Function | Description |
| :--- | :--- |
| `esp_err_t p4_touch_register_source(const p4_touch_source_desc_t *desc)` | Registers a poll-based developer driver (`poll_fn`, `poll_ms`, optional per-source `calib`). Up to `P4_TOUCH_MAX_SOURCES` (4) simultaneous sources. |
| `esp_err_t p4_touch_start_poller(void)` | Launches the Core 0 background poller task (`p4_touch_poll`) that invokes all registered `poll_fn` callbacks. |
| `esp_err_t p4_touch_inject_raw(p4_touch_source_type_t src, const p4_touch_raw_point_t *pts, size_t count)` | Push-based API for ISR/task-driven drivers. Automatically releases vanished contacts and runs calibration + gesture tracking. |
| `esp_err_t p4_touch_inject_point(p4_touch_source_type_t src, uint8_t pointer_id, int16_t x, int16_t y, float pressure, bool pressed)` | Push-based API for pre-calibrated screen-space sources (used automatically by `p4_sdio_link` for browser Virtual Display pointer/touch input). |

### Consuming Touch Events (Synth Firmware Side)
| Function | Description |
| :--- | :--- |
| `esp_err_t p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx)` | Registers a callback invoked immediately on every processed `p4_touch_event_t` (up to `P4_TOUCH_MAX_LISTENERS` = 8). |
| `bool p4_touch_poll_event(p4_touch_event_t *out_ev)` | Non-blocking pop from the 32-entry touch event ring queue (ideal for main-loop UI polling). |
| `bool p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y)` | Queries live contact state for `pointer_id`. |
| `bool p4_touch_in_rect(const p4_touch_event_t *ev, int16_t x, int16_t y, int16_t w, int16_t h)` | Inline hit-test helper for UI buttons and zones. |

---

## Example: Plugging In an I2C GT911 (Waveshare DSI IPS) Touch Driver

```c
#include "p4synth/p4_touch.h"

/* 1. Developer writes only the low-level I2C read for their touch IC (e.g. GT911) */
static size_t gt911_poll_cb(p4_touch_raw_point_t *out_pts, size_t max_pts, void *ctx)
{
    /* Read GT911 register 0x814E over I2C, populate out_pts[0..n-1] */
    uint8_t n = my_gt911_read_i2c_points(out_pts, max_pts);
    return n;
}

/* 2. Synth firmware consumes clean, calibrated events regardless of source */
static void on_synth_touch(const p4_touch_event_t *ev, void *ctx)
{
    if (ev->type == P4_TOUCH_TAP && p4_touch_in_rect(ev, 0, 0, 100, 26)) {
        next_synth_page();
    } else if (ev->type == P4_TOUCH_MOVE && ev->y >= 26) {
        /* Kaoss-style XY filter pad */
        p4_ctrl_set_value(CTRL_CUTOFF, (float)ev->x / 239.0f, P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(CTRL_RESO,   1.0f - (float)ev->y / 239.0f, P4_CTRL_SRC_HARDWARE);
    }
}

void init_touch(void)
{
    p4_touch_init(NULL);
    p4_touch_add_listener(on_synth_touch, NULL);

    p4_touch_source_desc_t gt911 = {
        .name      = "gt911_i2c",
        .type      = P4_TOUCH_SRC_I2C_CAP,
        .poll_fn   = gt911_poll_cb,
        .poll_ms   = 15,
        .use_calib = true,
        .calib     = { .raw_x_min = 0, .raw_x_max = 800,
                       .raw_y_min = 0, .raw_y_max = 480,
                       .screen_w  = 240, .screen_h = 240 },
    };
    p4_touch_register_source(&gt911);
    p4_touch_start_poller();
}
```
