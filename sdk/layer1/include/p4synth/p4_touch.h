#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_touch.h
 * @brief Multi-Touch Input Pipeline, 1-Euro Smoothing, Calibration & X-Finger Gesture Dispatcher.
 *
 * Unifies I2C capacitive panels (Goodix GT9271 10-point / GT911 5-point), SPI resistive
 * panels, and WebUI pointer events into normalized 1:1 display coordinates with adaptive
 * 125 Hz polling, per-finger events (DOWN/MOVE/UP/TAP/LONG_PRESS/CANCEL), live multi-point
 * snapshots, and an X-finger gesture recognizer (MULTI_TAP, MULTI_LONG_PRESS, MULTI_SWIPE,
 * PINCH, ROTATE, CHORD_CHANGE) with declarative synth action bindings.
 */

#define P4_TOUCH_MAX_POINTS             10
#define P4_TOUCH_MAX_SOURCES            4
#define P4_TOUCH_MAX_LISTENERS          8
#define P4_TOUCH_MAX_GESTURE_LISTENERS  8
#define P4_TOUCH_MAX_GESTURE_BINDINGS   16

typedef enum {
    P4_TOUCH_DOWN = 0,          /*!< New finger / pointer contact */
    P4_TOUCH_MOVE,              /*!< Active pointer moved */
    P4_TOUCH_UP,                /*!< Pointer released */
    P4_TOUCH_TAP,               /*!< Quick press + release within tap threshold */
    P4_TOUCH_LONG_PRESS,        /*!< Pointer held stationary >= long_press_ms */
    P4_TOUCH_CANCEL,            /*!< Contact cancelled (e.g. claimed by an X-finger gesture) */
} p4_touch_event_type_t;

typedef enum {
    P4_TOUCH_SRC_CUSTOM = 0,    /*!< Developer-provided custom transport/driver */
    P4_TOUCH_SRC_I2C_CAP,       /*!< I2C capacitive controller (e.g. GT9271 / GT911 / FT5x06 on Waveshare DSI) */
    P4_TOUCH_SRC_SPI_RES,       /*!< SPI resistive controller (e.g. XPT2046) */
    P4_TOUCH_SRC_WEBUI,         /*!< Browser Virtual Display pointer/touch over SDIO */
} p4_touch_source_type_t;

/**
 * @brief High-level X-finger multi-touch gesture types.
 */
typedef enum {
    P4_GESTURE_NONE = 0,
    P4_GESTURE_MULTI_TAP,        /*!< X fingers (2..10) tapped together within multi_tap_max_ms */
    P4_GESTURE_MULTI_LONG_PRESS, /*!< X fingers (2..10) held stationary >= multi_long_press_ms */
    P4_GESTURE_MULTI_SWIPE,      /*!< X fingers (2..10) swiped together in a cardinal direction */
    P4_GESTURE_PINCH,            /*!< 2+ finger spread/pinch (scale > 1.0 = zoom in, < 1.0 = zoom out) */
    P4_GESTURE_ROTATE,           /*!< 2-finger twist rotation (degrees, clockwise positive) */
    P4_GESTURE_CHORD_CHANGE,     /*!< Active finger count changed (for custom X-finger synth macros) */
} p4_touch_gesture_type_t;

/**
 * @brief Lifecycle phase of a multi-touch gesture event.
 */
typedef enum {
    P4_GESTURE_PHASE_DISCRETE = 0, /*!< One-shot event (MULTI_TAP, MULTI_LONG_PRESS, MULTI_SWIPE, CHORD_CHANGE) */
    P4_GESTURE_PHASE_BEGIN,        /*!< Continuous gesture started (PINCH, ROTATE) */
    P4_GESTURE_PHASE_UPDATE,       /*!< Continuous gesture updated (PINCH, ROTATE) */
    P4_GESTURE_PHASE_END,          /*!< Continuous gesture finished (PINCH, ROTATE) */
} p4_touch_gesture_phase_t;

/**
 * @brief Cardinal direction for P4_GESTURE_MULTI_SWIPE.
 */
typedef enum {
    P4_SWIPE_NONE = 0,
    P4_SWIPE_LEFT,
    P4_SWIPE_RIGHT,
    P4_SWIPE_UP,
    P4_SWIPE_DOWN,
} p4_touch_swipe_dir_t;

/**
 * @brief Raw touch contact sample produced by a developer's hardware driver.
 */
typedef struct {
    uint8_t  id;                /*!< Hardware contact/slot ID (0..P4_TOUCH_MAX_POINTS-1) */
    uint16_t raw_x;             /*!< Raw controller X coordinate */
    uint16_t raw_y;             /*!< Raw controller Y coordinate */
    uint16_t pressure;          /*!< Raw pressure / area (0..4095, or 1024 if binary) */
    bool     pressed;           /*!< true while contact is active */
} p4_touch_raw_point_t;

/**
 * @brief Live calibrated contact snapshot returned by p4_touch_get_active_points().
 */
typedef struct {
    uint8_t  pointer_id;        /*!< Multi-touch pointer ID (0..P4_TOUCH_MAX_POINTS-1) */
    int16_t  x;                 /*!< Current calibrated screen X */
    int16_t  y;                 /*!< Current calibrated screen Y */
    int16_t  start_x;           /*!< Contact start X */
    int16_t  start_y;           /*!< Contact start Y */
    float    pressure;          /*!< Normalized pressure (0.0 .. 1.0) */
    uint32_t down_ms;           /*!< Monotonic timestamp when this contact began */
} p4_touch_point_t;

/**
 * @brief Coordinate calibration & rotation mapping from raw controller space to display space.
 */
typedef struct {
    uint16_t raw_x_min;
    uint16_t raw_x_max;
    uint16_t raw_y_min;
    uint16_t raw_y_max;
    uint16_t screen_w;          /*!< Target display width (default 240) */
    uint16_t screen_h;          /*!< Target display height (default 240) */
    bool     swap_xy;           /*!< Swap X and Y axes (90/270 deg rotation) */
    bool     invert_x;          /*!< Mirror X axis */
    bool     invert_y;          /*!< Mirror Y axis */
} p4_touch_calibration_t;

#define P4_TOUCH_CALIB_DEFAULT(w, h) { \
    .raw_x_min = 0, .raw_x_max = (w),  \
    .raw_y_min = 0, .raw_y_max = (h),  \
    .screen_w  = (w), .screen_h = (h), \
    .swap_xy   = false,                \
    .invert_x  = false,                \
    .invert_y  = false,                \
}

/**
 * @brief Final processed per-finger touch event delivered to synth firmware.
 */
typedef struct {
    p4_touch_event_type_t  type;
    p4_touch_source_type_t source;
    uint8_t  pointer_id;        /*!< Multi-touch pointer ID (0..P4_TOUCH_MAX_POINTS-1) */
    uint8_t  active_count;      /*!< Total simultaneously pressed fingers at this instant */
    int16_t  x;                 /*!< Calibrated screen X (0..screen_w-1) */
    int16_t  y;                 /*!< Calibrated screen Y (0..screen_h-1) */
    int16_t  dx;                /*!< Delta X since previous event */
    int16_t  dy;                /*!< Delta Y since previous event */
    int16_t  start_x;           /*!< Contact start X */
    int16_t  start_y;           /*!< Contact start Y */
    float    pressure;          /*!< Normalized pressure (0.0 .. 1.0) */
    uint32_t timestamp_ms;      /*!< Monotonic timestamp in ms */
} p4_touch_event_t;

/**
 * @brief Processed X-finger multi-touch gesture event.
 */
typedef struct {
    p4_touch_gesture_type_t  type;
    p4_touch_gesture_phase_t phase;
    uint8_t                  fingers;       /*!< Finger count X involved in the gesture (1..10) */
    uint8_t                  prev_fingers;  /*!< Previous finger count (for P4_GESTURE_CHORD_CHANGE) */
    int16_t                  cx;            /*!< Live centroid X in screen coordinates */
    int16_t                  cy;            /*!< Live centroid Y in screen coordinates */
    int16_t                  start_cx;      /*!< Centroid X when the X-finger chord started */
    int16_t                  start_cy;      /*!< Centroid Y when the X-finger chord started */
    int16_t                  dx;            /*!< Centroid displacement X (cx - start_cx) */
    int16_t                  dy;            /*!< Centroid displacement Y (cy - start_cy) */
    p4_touch_swipe_dir_t     swipe_dir;     /*!< Cardinal direction for P4_GESTURE_MULTI_SWIPE */
    float                    velocity_px_s; /*!< Centroid speed in px/sec (for swipes) */
    float                    scale;         /*!< Cumulative pinch scale factor (1.0 at BEGIN) */
    float                    delta_scale;   /*!< Incremental pinch scale since previous UPDATE */
    float                    angle_deg;     /*!< Cumulative 2-finger rotation in degrees (CW positive) */
    float                    delta_deg;     /*!< Incremental rotation in degrees since previous UPDATE */
    uint32_t                 duration_ms;   /*!< Elapsed ms since chord formed */
    uint32_t                 timestamp_ms;  /*!< Monotonic timestamp in ms */
} p4_touch_gesture_t;

/**
 * @brief Thresholds & arbitration settings for the X-finger gesture recognizer.
 */
typedef struct {
    uint16_t chord_window_ms;          /*!< Window to group staggered finger landings (default 80 ms) */
    uint16_t multi_tap_max_ms;         /*!< Max chord hold duration for MULTI_TAP (default 320 ms) */
    uint16_t multi_long_press_ms;      /*!< Stationary hold duration for MULTI_LONG_PRESS (default 550 ms) */
    uint16_t swipe_min_px;             /*!< Min centroid travel for MULTI_SWIPE (default 40 px @ 240p, 90 px @ HD) */
    uint16_t pinch_min_px;             /*!< Min spread change to begin PINCH (default 14 px @ 240p, 28 px @ HD) */
    float    rotate_min_deg;           /*!< Min 2-finger angle delta to begin ROTATE (default 10.0 deg) */
    uint8_t  multi_tap_slop_px;        /*!< Max centroid drift for MULTI_TAP/LONG_PRESS (default 18 px @ 240p, 36 px @ HD) */
    bool     cancel_single_on_gesture; /*!< Emit P4_TOUCH_CANCEL on active pointers when a multi-finger gesture locks in */
} p4_touch_gesture_config_t;

#define P4_TOUCH_GESTURE_CONFIG_DEFAULT() { \
    .chord_window_ms          = 80,         \
    .multi_tap_max_ms         = 320,        \
    .multi_long_press_ms      = 550,        \
    .swipe_min_px             = 40,         \
    .pinch_min_px             = 14,         \
    .rotate_min_deg           = 10.0f,      \
    .multi_tap_slop_px        = 18,         \
    .cancel_single_on_gesture = true,       \
}

typedef struct {
    uint16_t screen_w;          /*!< Logical screen width (default 240) */
    uint16_t screen_h;          /*!< Logical screen height (default 240) */
    uint16_t tap_max_ms;        /*!< Max press duration for TAP gesture (default 280 ms) */
    uint16_t long_press_ms;     /*!< Hold duration for LONG_PRESS gesture (default 600 ms) */
    uint8_t  move_threshold_px; /*!< Minimum movement in pixels to emit MOVE (default 2 px) */
    uint8_t  tap_slop_px;       /*!< Max movement in pixels to still qualify as TAP (default 12 px) */
} p4_touch_config_t;

#define P4_TOUCH_CONFIG_DEFAULT() { \
    .screen_w          = 240,       \
    .screen_h          = 240,       \
    .tap_max_ms        = 280,       \
    .long_press_ms     = 600,       \
    .move_threshold_px = 2,         \
    .tap_slop_px       = 12,        \
}

/**
 * @brief Developer-implemented poll callback for a custom touch controller
 *        (e.g. I2C GT9271/GT911/FT5x06, SPI XPT2046, etc.).
 * @return Number of active touch points written into out_pts (0 if no finger down).
 */
typedef size_t (*p4_touch_poll_fn_t)(p4_touch_raw_point_t *out_pts, size_t max_pts, void *user_ctx);

typedef struct {
    const char             *name;       /*!< Human-readable driver name (e.g. "gt9271_i2c") */
    p4_touch_source_type_t  type;
    p4_touch_poll_fn_t      poll_fn;    /*!< Called periodically by Layer 1 Core 0 poller */
    void                   *user_ctx;   /*!< Passed back to poll_fn */
    uint16_t                poll_ms;    /*!< Poll interval in ms (default 15 ms = ~66 Hz) */
    p4_touch_calibration_t  calib;      /*!< Source-specific raw->screen calibration */
    bool                    use_calib;  /*!< true to apply calib, false to use global calib */
} p4_touch_source_desc_t;

typedef void (*p4_touch_cb_t)(const p4_touch_event_t *ev, void *user_ctx);
typedef void (*p4_touch_gesture_cb_t)(const p4_touch_gesture_t *g, void *user_ctx);

/**
 * @brief Declarative X-finger gesture-to-action binding for zero-boilerplate synth integration.
 */
typedef struct {
    p4_touch_gesture_type_t type;       /*!< Gesture type to match (e.g. P4_GESTURE_MULTI_SWIPE) */
    uint8_t                 fingers;    /*!< Exact finger count X (2..10), or 0 to match any X >= 2 */
    p4_touch_swipe_dir_t    swipe_dir;  /*!< Required direction for MULTI_SWIPE, or P4_SWIPE_NONE for any */
    p4_touch_gesture_cb_t   action;     /*!< Callback invoked when the gesture matches */
    void                   *user_ctx;   /*!< Optional user context passed to action */
} p4_touch_gesture_binding_t;

/**
 * @brief Initialize the Layer 1 Touch Input Subsystem (auto-scales thresholds for 7" HD displays).
 */
esp_err_t p4_touch_init(const p4_touch_config_t *cfg);

/**
 * @brief Update global raw->screen calibration & rotation.
 */
void p4_touch_set_calibration(const p4_touch_calibration_t *cal);

/**
 * @brief Configure X-finger gesture thresholds and single-touch cancellation policy.
 */
void p4_touch_set_gesture_config(const p4_touch_gesture_config_t *gcfg);

/**
 * @brief Register a poll-based developer touch controller source (I2C/SPI/custom).
 */
esp_err_t p4_touch_register_source(const p4_touch_source_desc_t *desc);

/**
 * @brief Start the Core 0 background poller task for all registered poll sources.
 */
esp_err_t p4_touch_start_poller(void);

/**
 * @brief Push raw multi-touch samples from an ISR/task/driver into Layer 1.
 *        Layer 1 applies calibration, tracks per-finger state, runs X-finger gesture
 *        recognition, and dispatches events to all listeners & queues.
 */
esp_err_t p4_touch_inject_raw(p4_touch_source_type_t src,
                              const p4_touch_raw_point_t *pts,
                              size_t count);

/**
 * @brief Push a single already-calibrated screen-space pointer sample
 *        (used by browser Virtual Display over SDIO or pre-calibrated drivers).
 */
esp_err_t p4_touch_inject_point(p4_touch_source_type_t src,
                                uint8_t pointer_id,
                                int16_t x, int16_t y,
                                float pressure,
                                bool pressed);

/**
 * @brief Register a callback to receive final processed per-finger touch events.
 */
esp_err_t p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx);

/**
 * @brief Register a callback to receive X-finger multi-touch gesture events.
 */
esp_err_t p4_touch_add_gesture_listener(p4_touch_gesture_cb_t cb, void *user_ctx);

/**
 * @brief Register a single declarative X-finger gesture binding.
 */
esp_err_t p4_touch_bind_gesture(const p4_touch_gesture_binding_t *binding);

/**
 * @brief Register an array of declarative X-finger gesture bindings in one call.
 */
esp_err_t p4_touch_bind_gestures(const p4_touch_gesture_binding_t *bindings, size_t count);

/**
 * @brief Remove all registered declarative gesture bindings (e.g. when switching UI screens).
 */
void p4_touch_clear_gesture_bindings(void);

/**
 * @brief Non-blocking pop of the next queued per-finger touch event (for main-loop polling).
 */
bool p4_touch_poll_event(p4_touch_event_t *out_ev);

/**
 * @brief Non-blocking pop of the next queued X-finger gesture event (for main-loop polling).
 */
bool p4_touch_poll_gesture(p4_touch_gesture_t *out_g);

/**
 * @brief Query current live contact state for a given pointer ID.
 */
bool p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y);

/**
 * @brief Return the number of currently active simultaneous touch points (0..P4_TOUCH_MAX_POINTS).
 */
uint8_t p4_touch_active_count(void);

/**
 * @brief Copy a thread-safe snapshot of all currently pressed fingers into out_pts.
 * @return Number of active points written (0..max_pts).
 */
size_t p4_touch_get_active_points(p4_touch_point_t *out_pts, size_t max_pts);

/**
 * @brief Utility: returns true if the touch event falls inside rectangle (x, y, w, h).
 */
static inline bool p4_touch_in_rect(const p4_touch_event_t *ev,
                                    int16_t x, int16_t y, int16_t w, int16_t h)
{
    return ev && ev->x >= x && ev->x < (x + w) && ev->y >= y && ev->y < (y + h);
}

/**
 * @brief Utility: returns true if a gesture's centroid (cx, cy) falls inside rectangle (x, y, w, h).
 */
static inline bool p4_touch_gesture_in_rect(const p4_touch_gesture_t *g,
                                            int16_t x, int16_t y, int16_t w, int16_t h)
{
    return g && g->cx >= x && g->cx < (x + w) && g->cy >= y && g->cy < (y + h);
}

/**
 * @brief Utility: map a touch X coordinate inside horizontal bar [bar_x, bar_x + bar_w] to [0.0, 1.0].
 */
static inline float p4_touch_slider_norm(int16_t touch_x, int16_t bar_x, int16_t bar_w)
{
    if (bar_w <= 1) return 0.0f;
    float v = (float)(touch_x - bar_x) / (float)(bar_w - 1);
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    return v;
}

#ifdef __cplusplus
}
#endif
