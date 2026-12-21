---
sidebar_position: 8
title: Touch Input (p4_touch.h)
---

# Pluggable Touch Input Subsystem (`p4_touch.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_touch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_touch.h)  
**Source**: [`sdk/layer1/input/p4_touch.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/input/p4_touch.c)

`p4_touch.h` decouples **hardware touch transport** (I2C capacitive GT911/FT5x06 on Waveshare MIPI-DSI IPS displays, SPI resistive XPT2046, custom pads, or browser Virtual Display pointer taps) from **synth UI logic**. Developers supply raw samples via a poll callback or push function, and Layer 1 performs calibration, rotation, 5-point tracking, and gesture synthesis.

---

## Coordinate Calibration & Gesture Math

Raw controller coordinates `(rx, ry)` are mapped to logical display space `(sx, sy)` in `[0, W-1] x [0, H-1]` via:

```text
sx = clamp(((rx - raw_x_min) * screen_w) / (raw_x_max - raw_x_min), 0, screen_w - 1)
sy = clamp(((ry - raw_y_min) * screen_h) / (raw_y_max - raw_y_min), 0, screen_h - 1)
```

with optional `swap_xy` (90°/270° rotation) before scaling and `invert_x` / `invert_y` mirroring after scaling. Division by zero is guarded (`span == 0 -> 1`).

---

## Function-Level API Reference

### `p4_touch_init()`
```c
esp_err_t p4_touch_init(const p4_touch_config_t *cfg);
```

| Field in `cfg` | Type & Default | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `screen_w`, `screen_h` | `uint16_t` (`240`, `240`) | Logical screen coordinate bounds for clamping and default 1:1 calibration. |
| `tap_max_ms` | `uint16_t` (`280 ms`) | Maximum contact duration to qualify as a `P4_TOUCH_TAP` on release. |
| `long_press_ms` | `uint16_t` (`600 ms`) | Stationary hold time before emitting `P4_TOUCH_LONG_PRESS` (useful for secondary synth menus or MIDI learn). |
| `move_threshold_px` | `uint8_t` (`2 px`) | Deadband preventing noisy capacitive/resistive ADC jitter from flooding `P4_TOUCH_MOVE` events. |
| `tap_slop_px` | `uint8_t` (`12 px`) | Maximum Manhattan displacement `\|x - start_x\|` or `\|y - start_y\|` tolerated while still recognizing a `TAP` or `LONG_PRESS`. |

---

### `p4_touch_set_calibration()`
```c
void p4_touch_set_calibration(const p4_touch_calibration_t *cal);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `cal` | `const p4_touch_calibration_t *` | Updates global raw-to-screen linear transform and axis orientation under mutex protection. |

---

### `p4_touch_register_source()` & `p4_touch_start_poller()`
```c
esp_err_t p4_touch_register_source(const p4_touch_source_desc_t *desc);
esp_err_t p4_touch_start_poller(void);
```

| Field in `desc` | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `name` | `const char *` | Driver identifier for logs (e.g. `"gt911_i2c"`). |
| `type` | `p4_touch_source_type_t` | Source tag (`CUSTOM`, `I2C_CAP`, `SPI_RES`, `WEBUI`) propagated in every emitted `p4_touch_event_t.source` and used to auto-release vanished contacts belonging to that source. |
| `poll_fn` | `p4_touch_poll_fn_t` | Developer function `size_t (*)(p4_touch_raw_point_t *out_pts, size_t max_pts, void *ctx)` returning active contact count (`0..5`). |
| `poll_ms` | `uint16_t` (default `15 ms` = 66 Hz) | Polling cadence on Core 0 (`p4_touch_poll` task) balancing responsiveness with I2C/SPI bus bandwidth. |
| `calib` / `use_calib` | `p4_touch_calibration_t`, `bool` | Per-source calibration override (e.g., an `800×480` GT911 panel coexisting with a `240×240` browser Virtual Display). |

---

### `p4_touch_inject_raw()` & `p4_touch_inject_point()`
```c
esp_err_t p4_touch_inject_raw(p4_touch_source_type_t src, const p4_touch_raw_point_t *pts, size_t count);
esp_err_t p4_touch_inject_point(p4_touch_source_type_t src, uint8_t pointer_id, int16_t x, int16_t y, float pressure, bool pressed);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `src` | `p4_touch_source_type_t` | Identifies which input pipeline produced the contact (`I2C_CAP`, `SPI_RES`, `WEBUI`, `CUSTOM`). |
| `pts`, `count` | `const p4_touch_raw_point_t *`, `size_t` (`0..5`) | Snapshot of all currently pressed raw points; any previously active slot owned by `src` missing from `pts` is automatically transitioned to `P4_TOUCH_UP` (+ `P4_TOUCH_TAP` if applicable). |
| `pointer_id` | `uint8_t` (`0..4`) | Multi-touch finger index for pre-calibrated point injection. |
| `x`, `y` | `int16_t` (`0..screen_w-1`, `0..screen_h-1`) | Pre-calibrated logical screen coordinates (used by `p4_sdio_link` for `0x0A` Web UI canvas pointer events). |
| `pressure` | `float` (`0.0..1.0`) | Normalized contact pressure (useful for expressive XY filter/timbre pads). |
| `pressed` | `bool` | `true` on contact/drag, `false` on finger lift. |

---

### `p4_touch_add_listener()`, `p4_touch_poll_event()`, `p4_touch_is_pressed()` & `p4_touch_in_rect()`
- `p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx)`: Registers up to 8 callbacks invoked synchronously on every emitted `p4_touch_event_t`.
- `p4_touch_poll_event(p4_touch_event_t *out_ev)`: Non-blocking pop from the 32-entry event ring buffer for main-loop polling.
- `p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y)`: Queries live contact state and last coordinates for `pointer_id`.
- `p4_touch_in_rect(const p4_touch_event_t *ev, int16_t x, int16_t y, int16_t w, int16_t h)`: Half-open hit-test `x <= ev->x < x + w && y <= ev->y < y + h`.
