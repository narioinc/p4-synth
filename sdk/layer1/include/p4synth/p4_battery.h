#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_battery.h
 * @brief Hardware-Agnostic Battery Telemetry Interface, LiPo Helpers & RGB565 UI Widgets.
 *
 * Defines a clean, zero-overhead abstraction between any user-supplied PMIC / fuel-gauge /
 * ADC battery driver (e.g. INA226, MAX17048, BQ27441, IP5306, or ESP32-P4 ADC divider +
 * charger STAT GPIOs) and Layer 1 synth UIs.
 *
 * No hardware PMIC driver is compiled or started automatically: applications register
 * their own `p4_battery_ops_t` backend (or push readings via `p4_battery_push_sample()`),
 * and UI code reads the cached telemetry via `p4_battery_get_cached()` and draws status
 * icons, badges, or detail cards with `p4_battery_draw_*()`.
 */

#define P4_BATT_CURRENT_UNKNOWN  ((int16_t)-32768)
#define P4_BATT_POWER_UNKNOWN    ((int32_t)(-2147483647 - 1))

typedef enum {
    P4_BATT_UNKNOWN = 0,       /*!< No driver registered or state unavailable */
    P4_BATT_DISCHARGING,       /*!< Running on battery power */
    P4_BATT_CHARGING,          /*!< External power connected, battery charging */
    P4_BATT_FULL,              /*!< External power connected, battery fully charged */
    P4_BATT_FAULT,             /*!< Charger / thermal / over-current fault */
    P4_BATT_EXTERNAL_ONLY,     /*!< External power present, no battery detected */
} p4_battery_state_t;

typedef struct {
    bool               present;           /*!< true if battery pack is detected */
    bool               usb_present;       /*!< true if external 5V / USB-C input is present */
    bool               low_battery;       /*!< true when below low threshold (default 20%) */
    bool               critical_battery;  /*!< true when below critical threshold (default 8%) */
    p4_battery_state_t state;             /*!< Charge / discharge state */
    uint16_t           voltage_mv;        /*!< Battery terminal voltage in mV (e.g. 3860) */
    int16_t            current_ma;        /*!< Signed current in mA (+chg / -dischg), or P4_BATT_CURRENT_UNKNOWN */
    int32_t            power_mw;          /*!< Signed power in mW, or P4_BATT_POWER_UNKNOWN */
    float              soc_pct;           /*!< State of charge [0.0 .. 100.0], or < 0.0f if unknown */
    float              temp_c;            /*!< Cell temperature in deg C, or NAN if unsupported */
    int32_t            time_to_empty_min; /*!< Estimated minutes remaining, or -1 if unknown */
    int32_t            time_to_full_min;  /*!< Estimated minutes to full, or -1 if unknown */
    uint64_t           timestamp_us;      /*!< esp_timer_get_time() when sample was captured */
    const char        *driver_name;       /*!< Registered backend name (e.g. "INA226", "ADC+TP4056") */
} p4_battery_info_t;

/**
 * @brief Pluggable hardware backend callbacks provided by the board/application developer.
 */
typedef struct {
    const char *name;                                              /*!< Short backend label */
    esp_err_t (*read)(void *user_ctx, p4_battery_info_t *out);     /*!< Poll hardware into *out (Core 0) */
    void      (*deinit)(void *user_ctx);                           /*!< Optional cleanup on unregister */
} p4_battery_ops_t;

/* ============================================================================
 * 1. Driver Registration & Telemetry Polling (Core 0)
 * ============================================================================ */

/**
 * @brief Register a user-supplied battery telemetry backend.
 *        Replaces any previously registered driver (calling its deinit if set).
 */
esp_err_t p4_battery_register_driver(const p4_battery_ops_t *ops, void *user_ctx);

/**
 * @brief Unregister the current battery backend and clear cached telemetry.
 */
void p4_battery_unregister_driver(void);

/**
 * @brief Returns true if a hardware telemetry driver is registered.
 */
bool p4_battery_has_driver(void);

/**
 * @brief Configure low and critical SoC alert thresholds (defaults: 20.0% / 8.0%).
 */
void p4_battery_set_thresholds(float low_pct, float critical_pct);

/**
 * @brief Poll the registered backend (Core 0), normalize derived fields (SoC from 1S LiPo OCV
 *        if driver left soc_pct < 0, power_mw from V*I, low/critical flags), cache the result,
 *        and optionally copy it into *out.
 *
 * @return ESP_OK on success, ESP_ERR_NOT_FOUND if no driver is registered, or driver error.
 */
esp_err_t p4_battery_poll(p4_battery_info_t *out);

/**
 * @brief Push a telemetry sample directly (for interrupt-driven or custom-task PMIC readers).
 *        Automatically derives missing SoC / power / threshold flags and updates the cache.
 */
void p4_battery_push_sample(const p4_battery_info_t *sample);

/**
 * @brief Copy the latest cached telemetry snapshot (safe for 30 FPS UI loops; performs zero I/O).
 */
void p4_battery_get_cached(p4_battery_info_t *out);

/**
 * @brief Initialize a p4_battery_info_t struct with safe "unknown" sentinels.
 */
void p4_battery_info_init(p4_battery_info_t *info);

/* ============================================================================
 * 2. LiPo & ADC Conversion Helpers
 * ============================================================================ */

/**
 * @brief Convert 1-cell (1S) LiPo/Li-Ion voltage in mV (3000..4200 mV) to State of Charge [0..100%].
 *        Uses a 12-point piecewise-linear resting/light-load LiPo discharge curve.
 */
float p4_battery_lipo_1s_mv_to_soc(uint16_t voltage_mv);

/**
 * @brief Scale an ADC pin voltage (in mV) back to battery voltage across a resistor divider.
 *        vbat_mv = adc_mv * (r_top_ohm + r_bot_ohm) / r_bot_ohm.
 */
uint16_t p4_battery_adc_mv_to_vbat_mv(uint32_t adc_mv, uint32_t r_top_ohm, uint32_t r_bot_ohm);

/**
 * @brief Exponential moving average helper for smoothing noisy ADC battery readings.
 */
float p4_battery_ema_filter(float prev, float sample, float alpha);

/**
 * @brief Human-readable short string for p4_battery_state_t ("CHG", "FULL", "BAT", "USB", "FLT", "---").
 */
const char *p4_battery_state_str(p4_battery_state_t state);

/* ============================================================================
 * 3. Native RGB565 UI Widgets (p4_gfx_*)
 * ============================================================================ */

/**
 * @brief Draw a crisp battery icon (outline, terminal nub, color-coded fill bar, and
 *        charging lightning bolt) at (x, y) of size (w x h). Recommended min size: 32x16.
 */
void p4_battery_draw_icon(int x, int y, int w, int h,
                          const p4_battery_info_t *info, uint16_t bg_col);

/**
 * @brief Draw a compact header-bar pill badge combining the battery icon + percentage / state
 *        (e.g. "[icon] 86%" or "[icon] CHG"). Recommended size: 120x36 (HD) or 72x20 (240x240).
 */
void p4_battery_draw_badge(int x, int y, int w, int h,
                           const p4_battery_info_t *info,
                           uint16_t panel_col, uint16_t border_col);

/**
 * @brief Draw a detailed Settings-page battery telemetry card showing SoC bar, voltage,
 *        current, power, temperature (if valid), state, and driver name.
 *        Recommended size: >= 360x160 on 1280x720 HD displays.
 */
void p4_battery_draw_detail_card(int x, int y, int w, int h,
                                 const p4_battery_info_t *info,
                                 uint16_t panel_col, uint16_t border_col);

#ifdef __cplusplus
}
#endif
