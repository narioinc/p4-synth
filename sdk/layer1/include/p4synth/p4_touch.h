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
 * @brief Multi-Touch Input Pipeline, 1-Euro Smoothing, Calibration & Gesture Dispatcher.
 *
 * Unifies I2C capacitive panels (Goodix GT9271/GT911), SPI resistive panels, and
 * WebUI pointer events into normalized 1:1 display coordinates with adaptive 125 Hz
 * polling, tap/long-press gestures, and hit-test helpers.
 */

#define P4_TOUCH_MAX_POINTS     5
#define P4_TOUCH_MAX_SOURCES    4
#define P4_TOUCH_MAX_LISTENERS  8

typedef enum {
    P4_TOUCH_DOWN = 0,          /*!< New finger / pointer contact */
    P4_TOUCH_MOVE,              /*!< Active pointer moved */
    P4_TOUCH_UP,                /*!< Pointer released */
    P4_TOUCH_TAP,               /*!< Quick press + release within tap threshold */
    P4_TOUCH_LONG_PRESS,        /*!< Pointer held stationary >= long_press_ms */
    P4_TOUCH_CANCEL,            /*!< Contact cancelled */
} p4_touch_event_type_t;

typedef enum {
    P4_TOUCH_SRC_CUSTOM = 0,    /*!< Developer-provided custom transport/driver */
    P4_TOUCH_SRC_I2C_CAP,       /*!< I2C capacitive controller (e.g. GT911 / FT5x06 on Waveshare DSI) */
    P4_TOUCH_SRC_SPI_RES,       /*!< SPI resistive controller (e.g. XPT2046) */
    P4_TOUCH_SRC_WEBUI,         /*!< Browser Virtual Display pointer/touch over SDIO */
} p4_touch_source_type_t;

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
 * @brief Final processed touch event delivered to synth firmware.
 */
typedef struct {
    p4_touch_event_type_t  type;
    p4_touch_source_type_t source;
    uint8_t  pointer_id;        /*!< Multi-touch pointer ID (0..4) */
    int16_t  x;                 /*!< Calibrated screen X (0..screen_w-1) */
    int16_t  y;                 /*!< Calibrated screen Y (0..screen_h-1) */
    int16_t  dx;                /*!< Delta X since previous event */
    int16_t  dy;                /*!< Delta Y since previous event */
    int16_t  start_x;           /*!< Contact start X */
    int16_t  start_y;           /*!< Contact start Y */
    float    pressure;          /*!< Normalized pressure (0.0 .. 1.0) */
    uint32_t timestamp_ms;      /*!< Monotonic timestamp in ms */
} p4_touch_event_t;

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
 *        (e.g. I2C GT911/FT5x06, SPI XPT2046, etc.).
 * @return Number of active touch points written into out_pts (0 if no finger down).
 */
typedef size_t (*p4_touch_poll_fn_t)(p4_touch_raw_point_t *out_pts, size_t max_pts, void *user_ctx);

typedef struct {
    const char             *name;       /*!< Human-readable driver name (e.g. "gt911_i2c") */
    p4_touch_source_type_t  type;
    p4_touch_poll_fn_t      poll_fn;    /*!< Called periodically by Layer 1 Core 0 poller */
    void                   *user_ctx;   /*!< Passed back to poll_fn */
    uint16_t                poll_ms;    /*!< Poll interval in ms (default 15 ms = ~66 Hz) */
    p4_touch_calibration_t  calib;      /*!< Source-specific raw->screen calibration */
    bool                    use_calib;  /*!< true to apply calib, false to use global calib */
} p4_touch_source_desc_t;

typedef void (*p4_touch_cb_t)(const p4_touch_event_t *ev, void *user_ctx);

/**
 * @brief Initialize the Layer 1 Touch Input Subsystem.
 */
esp_err_t p4_touch_init(const p4_touch_config_t *cfg);

/**
 * @brief Update global raw->screen calibration & rotation.
 */
void p4_touch_set_calibration(const p4_touch_calibration_t *cal);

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
 *        Layer 1 applies calibration, tracks per-finger state, and dispatches
 *        final p4_touch_event_t events to all listeners & the event queue.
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
 * @brief Register a callback to receive final processed touch events.
 */
esp_err_t p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx);

/**
 * @brief Non-blocking pop of the next queued touch event (for main-loop polling).
 */
bool p4_touch_poll_event(p4_touch_event_t *out_ev);

/**
 * @brief Query current live contact state for a given pointer ID.
 */
bool p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y);

/**
 * @brief Utility: returns true if the touch event falls inside rectangle (x, y, w, h).
 */
static inline bool p4_touch_in_rect(const p4_touch_event_t *ev,
                                    int16_t x, int16_t y, int16_t w, int16_t h)
{
    return ev && ev->x >= x && ev->x < (x + w) && ev->y >= y && ev->y < (y + h);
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
