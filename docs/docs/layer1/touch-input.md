---
sidebar_position: 8
title: Touch Input & X-Finger Gestures (p4_touch.h)
---

# Pluggable Multi-Touch & X-Finger Gesture Subsystem (`p4_touch.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_touch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_touch.h)  
**Source**: [`sdk/layer1/input/p4_touch.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/input/p4_touch.c)

`p4_touch.h` decouples **hardware touch transport** (Goodix GT9271 10-point capacitive I2C on the Waveshare 7" DSI Touch LCD Type A, GT911/FT5x06, SPI resistive XPT2046, custom pads, or browser Virtual Display pointer events) from **synth UI logic**. Layer 1 performs calibration, 1-Euro adaptive low-pass smoothing, **up to 10-point simultaneous contact tracking**, per-finger events, and a built-in **X-finger multi-touch gesture recognizer** with declarative action bindings.

---

## 1. Per-Finger Touch Events (`p4_touch_event_type_t`)

Every individual contact (`pointer_id` `0..9`) emits normalized screen-space `p4_touch_event_t` events:

| Event | Trigger Condition | Key Payload Fields |
| :--- | :--- | :--- |
| `P4_TOUCH_DOWN` | New finger / pointer contacts the display | `pointer_id`, `active_count`, `x`, `y`, `start_x`, `start_y`, `pressure`, `timestamp_ms` |
| `P4_TOUCH_MOVE` | Active pointer moves `>= move_threshold_px` (1-Euro filtered) | `x`, `y`, `dx`, `dy`, `active_count`, `pressure` |
| `P4_TOUCH_UP` | Finger lifted or vanishes from controller scan | `x`, `y`, `dx`, `dy`, `active_count` |
| `P4_TOUCH_TAP` | Released within `tap_max_ms` (`280 ms`) and within `tap_slop_px` | `x`, `y`, `start_x`, `start_y` |
| `P4_TOUCH_LONG_PRESS` | Held stationary within `tap_slop_px` for `>= long_press_ms` (`600 ms`) | `x`, `y`, `start_x`, `start_y` |
| `P4_TOUCH_CANCEL` | Contact cancelled when an X-finger gesture claims the interaction | `pointer_id`, `active_count`, `x`, `y` |

> **Adaptive Polling & 1-Euro Filter**: While any finger is touching the display, the Core 0 poller runs at **125 Hz (`8 ms`)** and drops to **~31 Hz (`32 ms`)** when idle. Coordinates pass through a 1-Euro adaptive low-pass filter so held sliders stay rock-solid while fast sweeps have near-zero lag.

---

## 2. X-Finger Multi-Touch Gestures (`p4_touch_gesture_type_t`)

When **2 to 10 fingers** contact the screen, Layer 1 tracks the multi-touch chord centroid `(cx, cy)`, mean spread radius, and 2-finger angle, emitting high-level `p4_touch_gesture_t` events:

| Gesture | Finger Count (`fingers`) | Phase (`p4_touch_gesture_phase_t`) | Key Payload Fields | Typical Synth Use Cases |
| :--- | :--- | :--- | :--- | :--- |
| `P4_GESTURE_MULTI_TAP` | `2..10` | `DISCRETE` | `fingers`, `cx`, `cy`, `duration_ms` | 2-finger tap = Reset/Undo; 3-finger tap = Play/Stop; 4-finger tap = Global Settings |
| `P4_GESTURE_MULTI_LONG_PRESS` | `2..10` | `DISCRETE` | `fingers`, `cx`, `cy`, `duration_ms` | 2-finger hold = MIDI Learn / Lock; 3-finger hold = Panic / All Notes Off |
| `P4_GESTURE_MULTI_SWIPE` | `2..10` | `DISCRETE` | `fingers`, `swipe_dir` (`LEFT/RIGHT/UP/DOWN`), `dx`, `dy`, `velocity_px_s` | 2-finger swipe = Bank A/B; 3-finger swipe = Page switch; 4-finger swipe down = Settings |
| `P4_GESTURE_PINCH` | `2..10` | `BEGIN` → `UPDATE` → `END` | `fingers`, `scale`, `delta_scale`, `cx`, `cy` | Waveform zoom (`P4-CHOP` / `P4-GRANULAR`), filter Q / bandwidth spread |
| `P4_GESTURE_ROTATE` | `2` | `BEGIN` → `UPDATE` → `END` | `angle_deg`, `delta_deg`, `cx`, `cy` | Virtual rotary knob twist anywhere on screen |
| `P4_GESTURE_CHORD_CHANGE` | `0..10` | `DISCRETE` | `fingers`, `prev_fingers`, `cx`, `cy` | Custom X-finger state machines & live finger-count HUDs |

### Chord Window & Single-Touch Arbitration
- **Staggered Finger Grouping (`chord_window_ms = 80 ms`)**: Humans rarely land 3 or 4 fingers on the exact same 8 ms scan. Additional fingers landing within `80 ms` of the chord start promote `fingers` (e.g., `2 -> 3 -> 4`) cleanly before any gesture locks in.
- **Automatic Single-Touch Cancellation (`cancel_single_on_gesture = true`)**: As soon as a multi-finger chord forms or locks into a gesture, Layer 1 emits `P4_TOUCH_CANCEL` on all active single-finger pointers and suppresses their `MOVE`/`UP`/`TAP` events until lift. This prevents a 3-finger page swipe or 2-finger pinch from accidentally dragging a fader underneath.

---

## 3. Quick Synth Integration Examples

### Option A: Declarative X-Finger Action Table (Recommended)
Bind 2-, 3-, or 4-finger gestures directly to synth callbacks in a few lines:

```c
#include "p4synth/p4_touch.h"

static void on_next_page(const p4_touch_gesture_t *g, void *ctx) {
    (void)g; (void)ctx;
    ui_switch_page(+1);
}

static void on_prev_page(const p4_touch_gesture_t *g, void *ctx) {
    (void)g; (void)ctx;
    ui_switch_page(-1);
}

static void on_two_finger_tap(const p4_touch_gesture_t *g, void *ctx) {
    (void)ctx;
    if (p4_touch_gesture_in_rect(g, 0, 60, 1280, 600)) {
        synth_undo_last_edit();
    }
}

static void on_waveform_pinch(const p4_touch_gesture_t *g, void *ctx) {
    (void)ctx;
    if (g->phase == P4_GESTURE_PHASE_UPDATE) {
        waveform_zoom *= g->delta_scale;
    }
}

void synth_ui_init_gestures(void)
{
    static const p4_touch_gesture_binding_t s_bindings[] = {
        { P4_GESTURE_MULTI_SWIPE,      3, P4_SWIPE_LEFT,  on_next_page,      NULL },
        { P4_GESTURE_MULTI_SWIPE,      3, P4_SWIPE_RIGHT, on_prev_page,      NULL },
        { P4_GESTURE_MULTI_TAP,        2, P4_SWIPE_NONE,  on_two_finger_tap, NULL },
        { P4_GESTURE_PINCH,            2, P4_SWIPE_NONE,  on_waveform_pinch, NULL },
    };
    p4_touch_bind_gestures(s_bindings, sizeof(s_bindings) / sizeof(s_bindings[0]));
}
```

### Option B: Direct Listener or Main-Loop Polling
```c
/* Callback style */
p4_touch_add_gesture_listener(my_gesture_cb, NULL);

/* Or non-blocking poll inside the UI render loop */
p4_touch_gesture_t g;
while (p4_touch_poll_gesture(&g)) {
    if (g.type == P4_GESTURE_MULTI_LONG_PRESS && g.fingers == 3) {
        synth_all_notes_off();
    }
}
```

### Option C: Live Multi-Point Snapshot (Polyphonic Pads / Keyboard)
For polyphonic touch keyboards or drum pads where you want all simultaneous finger coordinates at once:

```c
p4_touch_point_t pts[P4_TOUCH_MAX_POINTS];
size_t n = p4_touch_get_active_points(pts, P4_TOUCH_MAX_POINTS);
for (size_t i = 0; i < n; i++) {
    int pad = p4_ui_touch_pad_grid(pad_rect, 4, 4, pts[i].x, pts[i].y);
    /* trigger or sustain voice for pts[i].pointer_id */
}
```

---

## 4. Coordinate Calibration Math

Raw controller coordinates `(rx, ry)` are mapped to logical display space `(sx, sy)` in `[0, W-1] x [0, H-1]` via:

```text
sx = clamp(((rx - raw_x_min) * screen_w) / (raw_x_max - raw_x_min), 0, screen_w - 1)
sy = clamp(((ry - raw_y_min) * screen_h) / (raw_y_max - raw_y_min), 0, screen_h - 1)
```

with optional `swap_xy` (90°/270° rotation) before scaling and `invert_x` / `invert_y` mirroring after scaling. Division by zero is guarded (`span == 0 -> 1`).

---

## 5. Function-Level API Reference

### `p4_touch_init()` & `p4_touch_set_gesture_config()`
```c
esp_err_t p4_touch_init(const p4_touch_config_t *cfg);
void p4_touch_set_gesture_config(const p4_touch_gesture_config_t *gcfg);
```

When `cfg == NULL`, `p4_touch_init()` auto-detects the active display dimensions (`p4_display_width()` × `p4_display_height()`) and automatically scales touch & gesture thresholds for `1280×720` HD screens:

| Parameter | 240×240 Default | 1280×720 HD Default | Purpose |
| :--- | :--- | :--- | :--- |
| `tap_max_ms` | `280 ms` | `280 ms` | Max press duration for single-finger `P4_TOUCH_TAP` |
| `long_press_ms` | `600 ms` | `600 ms` | Stationary hold duration for `P4_TOUCH_LONG_PRESS` |
| `move_threshold_px` | `2 px` | `4 px` | Deadband before emitting `P4_TOUCH_MOVE` |
| `tap_slop_px` | `12 px` | `28 px` | Max drift tolerated for single-finger tap / long press |
| `chord_window_ms` | `80 ms` | `80 ms` | Window to group staggered landings into an X-finger chord |
| `multi_tap_max_ms` | `320 ms` | `320 ms` | Max hold duration for `P4_GESTURE_MULTI_TAP` |
| `multi_long_press_ms` | `550 ms` | `550 ms` | Stationary hold duration for `P4_GESTURE_MULTI_LONG_PRESS` |
| `swipe_min_px` | `40 px` | `90 px` | Minimum centroid travel for `P4_GESTURE_MULTI_SWIPE` |
| `pinch_min_px` | `14 px` | `28 px` | Minimum spread delta to begin `P4_GESTURE_PINCH` |
| `rotate_min_deg` | `10.0°` | `10.0°` | Minimum 2-finger angle delta to begin `P4_GESTURE_ROTATE` |
| `multi_tap_slop_px` | `18 px` | `36 px` | Max centroid drift tolerated for multi-tap / multi-long-press |
| `cancel_single_on_gesture` | `true` | `true` | Automatically emit `P4_TOUCH_CANCEL` on active pointers when a multi-finger gesture begins |

---

### Calibration, Sources & Injection
- `p4_touch_set_calibration(const p4_touch_calibration_t *cal)`: Updates global raw-to-screen linear transform and axis orientation under mutex protection.
- `p4_touch_register_source(const p4_touch_source_desc_t *desc)` & `p4_touch_start_poller()`: Registers up to 4 poll-based hardware drivers (`I2C_CAP`, `SPI_RES`, `CUSTOM`) polled on Core 0.
- `p4_touch_inject_raw(src, pts, count)`: Pushes a multi-point raw snapshot (`0..10` points), auto-releasing vanished slots and running the X-finger gesture recognizer.
- `p4_touch_inject_point(src, pointer_id, x, y, pressure, pressed)`: Pushes a single pre-calibrated screen-space contact (used by WebUI Virtual Display over SDIO).

---

### Listeners, Polling, Bindings & Helpers
- `p4_touch_add_listener(cb, user_ctx)` / `p4_touch_poll_event(out_ev)`: Subscribe to or poll per-finger `p4_touch_event_t` events (up to 8 listeners, 32-entry ring buffer).
- `p4_touch_add_gesture_listener(cb, user_ctx)` / `p4_touch_poll_gesture(out_g)`: Subscribe to or poll X-finger `p4_touch_gesture_t` events (up to 8 listeners, 16-entry ring buffer).
- `p4_touch_bind_gesture(binding)` / `p4_touch_bind_gestures(bindings, count)` / `p4_touch_clear_gesture_bindings()`: Manage up to 16 declarative X-finger action bindings (`fingers = 0` matches any `X >= 2`; `swipe_dir = P4_SWIPE_NONE` matches any direction).
- `p4_touch_is_pressed(pointer_id, &x, &y)`: Query live state of a single contact slot.
- `p4_touch_active_count()` & `p4_touch_get_active_points(out_pts, max_pts)`: Thread-safe live count and full multi-touch point snapshot.
- `p4_touch_in_rect(ev, x, y, w, h)` & `p4_touch_gesture_in_rect(g, x, y, w, h)`: Half-open hit-test helpers.
- `p4_touch_slider_norm(touch_x, bar_x, bar_w)`: Maps horizontal touch coordinate to `[0.0, 1.0]`.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_touch_init()` / `start_poller()` | Core 0 (`8 KB` poller task stack) | Runs adaptive I2C0 polling (`125 Hz` active / `~31 Hz` idle) on `GPIO 7/8` shared with ES8311 & MCP23017s. Polling faster than `8 ms` (`125 Hz`) wastes I2C bandwidth without improving GT9271's `60 Hz` hardware scan rate. | Leave default `poll_ms = 15` (auto-adapts to `8 ms` / `32 ms`); call `p4_touch_init(NULL)` **after** `p4_display_init_native()` so HD (`1280×720`) slop and gesture thresholds auto-scale. |
| `p4_touch_add_listener()` / `add_gesture_listener()` / `bind_gestures()` | Core 0 (`p4_touch_poll` task) | Listeners execute **synchronously inside `p4_touch_poll`**. Heavy drawing (`p4_gfx_*`), SD I/O, or blocking waits inside a touch callback will stall touch polling and drop lift-up (`P4_TOUCH_UP`) events! | Keep touch/gesture callbacks tiny (`< 100 µs`): only call `p4_ctrl_set_value()`, post a Core 1 event, or set a UI dirty flag — do all rendering in the main UI loop. |
| `p4_touch_poll_event()` / `poll_gesture()` | Core 0 UI loop | Ring buffers hold `32` touch events and `16` gesture events. If polled slower than `15 Hz` during rapid multi-finger sweeps, older `MOVE` events may be dropped. | Drain the entire queue with `while (p4_touch_poll_event(&ev))` every UI frame (`25–30 Hz`). |
| `p4_touch_inject_raw()` / `inject_point()` | Core 0 (takes internal mutex) | Never call from an ISR or from Core 1! | Defer hardware INT-pin wakeups to a Core 0 task notification before calling `p4_touch_inject_raw()`. |
| `p4_touch_get_active_points()` / `active_count()` | Core 0 (mutex-locked) | Safe for polyphonic touch-pad loops; avoid calling from Core 1. | Stack-allocate `p4_touch_point_t pts[P4_TOUCH_MAX_POINTS]` (`160 B`) on Core 0 only when rendering/scanning polyphonic pads. |
