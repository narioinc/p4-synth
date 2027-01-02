---
title: Battery Telemetry & Power UI Widgets
sidebar_position: 21
---

# Battery Telemetry & Power UI Widgets (`p4_battery.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_battery.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_battery.h)  
**Source**: [`sdk/layer1/system/p4_battery.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/system/p4_battery.c)

`p4_battery` provides a **hardware-agnostic battery telemetry interface**, **1S LiPo & ADC conversion helpers**, and **native RGB565 UI widgets** (`p4_gfx_*`) for Layer 1 synths.

Because different ESP32-P4 boards use different PMICs, fuel gauges, or discrete resistor dividers (e.g., **INA226** on M5Stack Tab5, **MAX17048 / BQ27441** over I²C, or **ESP32-P4 ADC + charger `CHG`/`STDBY` GPIOs** on a custom P4-One carrier), Layer 1 **does not hardcode or auto-start any PMIC driver**. Instead, your board/application registers a lightweight `p4_battery_ops_t` callback (or pushes readings via `p4_battery_push_sample()`), and any synth UI reads the cached snapshot and draws crisp battery indicators with zero I²C/ADC calls on Core 1.

---

## Constants, Enum & Structs

```c
#define P4_BATT_CURRENT_UNKNOWN  ((int16_t)-32768)
#define P4_BATT_POWER_UNKNOWN    ((int32_t)(-2147483647 - 1))

typedef enum {
    P4_BATT_UNKNOWN = 0,       /* No driver registered or state unavailable */
    P4_BATT_DISCHARGING,       /* Running on battery power */
    P4_BATT_CHARGING,          /* External power connected, battery charging */
    P4_BATT_FULL,              /* External power connected, battery fully charged */
    P4_BATT_FAULT,             /* Charger / thermal / over-current fault */
    P4_BATT_EXTERNAL_ONLY,     /* External power present, no battery detected */
} p4_battery_state_t;

typedef struct {
    bool               present;           /* true if battery pack is detected */
    bool               usb_present;       /* true if external 5V / USB-C input is present */
    bool               low_battery;       /* true when discharging <= low threshold (default 20%) */
    bool               critical_battery;  /* true when discharging <= critical threshold (default 8%) */
    p4_battery_state_t state;             /* Charge / discharge state */
    uint16_t           voltage_mv;        /* Battery terminal voltage in mV (e.g. 3860) */
    int16_t            current_ma;        /* Signed current in mA (+chg / -dischg), or P4_BATT_CURRENT_UNKNOWN */
    int32_t            power_mw;          /* Signed power in mW, or P4_BATT_POWER_UNKNOWN */
    float              soc_pct;           /* State of charge [0.0 .. 100.0], or < 0.0f if unknown */
    float              temp_c;            /* Cell temperature in deg C, or NAN if unsupported */
    int32_t            time_to_empty_min; /* Estimated minutes remaining, or -1 if unknown */
    int32_t            time_to_full_min;  /* Estimated minutes to full, or -1 if unknown */
    uint64_t           timestamp_us;      /* esp_timer_get_time() when sample was captured */
    const char        *driver_name;       /* Registered backend name (e.g. "INA226", "ADC+TP4056") */
} p4_battery_info_t;

typedef struct {
    const char *name;                                          /* Short backend label */
    esp_err_t (*read)(void *user_ctx, p4_battery_info_t *out); /* Poll hardware into *out (Core 0) */
    void      (*deinit)(void *user_ctx);                       /* Optional cleanup on unregister */
} p4_battery_ops_t;
```

---

## API Reference

### 1. Driver Registration, Polling & Cache

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `esp_err_t p4_battery_register_driver(const p4_battery_ops_t *ops, void *user_ctx)` | Core 0 | Registers a user-supplied backend (`ops->read` required). Calls `deinit` on any previously registered driver and resets the cache. |
| `void p4_battery_unregister_driver(void)` | Core 0 | Unregisters the active backend, calls its optional `deinit`, and clears the cached telemetry. |
| `bool p4_battery_has_driver(void)` | Core 0/1 | Returns `true` if a battery telemetry backend is currently registered. |
| `void p4_battery_set_thresholds(float low_pct, float critical_pct)` | Core 0 | Configures `low_battery` (clamped `5..50%`, default `20%`) and `critical_battery` (clamped `1..low-2%`, default `8%`). |
| `esp_err_t p4_battery_poll(p4_battery_info_t *out)` | Core 0 | Invokes `ops->read()`, auto-fills `soc_pct` from `p4_battery_lipo_1s_mv_to_soc()` if `< 0`, auto-computes `power_mw` from `V * I` if unknown, evaluates `low_battery`/`critical_battery`, updates cache, and optionally copies into `*out`. Returns `ESP_ERR_NOT_FOUND` if no driver is registered. |
| `void p4_battery_push_sample(const p4_battery_info_t *sample)` | Core 0 | Push-based alternative for interrupt-driven or dedicated-task PMIC readers. Runs the same normalization and updates the cache. |
| `void p4_battery_get_cached(p4_battery_info_t *out)` | Core 0 | Zero-I/O copy of the latest cached telemetry snapshot (safe for 30 FPS UI loops). |
| `void p4_battery_info_init(p4_battery_info_t *info)` | Core 0 | Initializes `*info` with safe "unknown" sentinels (`P4_BATT_UNKNOWN`, `soc_pct = -1.0f`, `temp_c = NAN`, etc.). |

### 2. LiPo & ADC Conversion Helpers

| Function | Arguments & Behavior |
| :--- | :--- |
| `float p4_battery_lipo_1s_mv_to_soc(uint16_t voltage_mv)` | Converts 1S LiPo voltage (`3000..4200 mV`) to `[0.0 .. 100.0]%` using a 12-point piecewise-linear discharge curve. |
| `uint16_t p4_battery_adc_mv_to_vbat_mv(uint32_t adc_mv, uint32_t r_top_ohm, uint32_t r_bot_ohm)` | Scales an ADC reading in mV back to pack voltage: `adc_mv * (r_top + r_bot) / r_bot`. |
| `float p4_battery_ema_filter(float prev, float sample, float alpha)` | First-order exponential moving average (`prev + alpha * (sample - prev)`) for smoothing noisy ADC voltage samples. |
| `const char *p4_battery_state_str(p4_battery_state_t state)` | Returns compact status strings: `"BAT"`, `"CHG"`, `"FULL"`, `"USB"`, `"FLT"`, or `"---"`. |

### 3. Native RGB565 UI Widgets (`p4_gfx_*`)

| Function | Arguments & Behavior |
| :--- | :--- |
| `void p4_battery_draw_icon(int x, int y, int w, int h, const p4_battery_info_t *info, uint16_t bg_col)` | Draws a crisp battery outline, positive terminal nub, color-coded fill bar (green / amber / red / cyan when charging), and a white lightning-bolt overlay while `P4_BATT_CHARGING`. Minimum size: `16×10` (recommended `34×18` on 7" HD). |
| `void p4_battery_draw_badge(int x, int y, int w, int h, const p4_battery_info_t *info, uint16_t panel_col, uint16_t border_col)` | Draws a compact header-bar pill (`[icon] 86%` or `[icon] USB`). Auto-switches font scale (`scale=2` when `h >= 28`, `scale=1` for `240×240`). Highlights border red on `critical_battery`. |
| `void p4_battery_draw_detail_card(int x, int y, int w, int h, const p4_battery_info_t *info, uint16_t panel_col, uint16_t border_col)` | Draws a Settings-page telemetry card (`>= 240×120`, recommended `380×160` on HD) with icon, state badge, SoC bar, Voltage, Current/Power (or USB + driver name), and optional cell temperature. |

---

## Example: Plugging In an ADC Divider + Charger STAT Driver & Drawing the Badge

```c
#include "p4synth/p4_battery.h"
#include "driver/gpio.h"

static float s_vbat_filt_mv = 3900.0f;

static esp_err_t my_adc_batt_read(void *ctx, p4_battery_info_t *out)
{
    (void)ctx;
    uint32_t adc_mv = read_my_batt_adc_mv(); /* Your calibrated ADC1 channel */
    uint16_t raw_mv = p4_battery_adc_mv_to_vbat_mv(adc_mv, 100000, 100000); /* 100k/100k divider */
    s_vbat_filt_mv  = p4_battery_ema_filter(s_vbat_filt_mv, (float)raw_mv, 0.15f);

    bool chg_n   = (gpio_get_level(GPIO_NUM_24) == 0); /* Active-low CHG pin */
    bool stdby_n = (gpio_get_level(GPIO_NUM_25) == 0); /* Active-low STDBY/DONE pin */

    out->present     = (s_vbat_filt_mv > 2500.0f);
    out->usb_present = (chg_n || stdby_n);
    out->voltage_mv  = (uint16_t)(s_vbat_filt_mv + 0.5f);
    out->soc_pct     = -1.0f; /* Auto-computed via p4_battery_lipo_1s_mv_to_soc() */
    out->state       = chg_n ? P4_BATT_CHARGING : (stdby_n ? P4_BATT_FULL : P4_BATT_DISCHARGING);
    return ESP_OK;
}

void init_battery_ui(void)
{
    static const p4_battery_ops_t ops = {
        .name   = "ADC+LI-CHG",
        .read   = my_adc_batt_read,
        .deinit = NULL,
    };
    p4_battery_register_driver(&ops, NULL);
}

/* Inside your Core 0 UI loop (poll every ~1s, draw every frame from cache): */
void draw_header_battery(void)
{
    p4_battery_info_t batt;
    p4_battery_get_cached(&batt);
    if (p4_battery_has_driver()) {
        p4_battery_draw_badge(990, 10, 120, 42, &batt,
                              p4_rgb565(24, 34, 60), p4_rgb565(46, 66, 108));
    }
}
```
