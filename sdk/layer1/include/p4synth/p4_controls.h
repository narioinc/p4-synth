#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_controls.h
 * @brief Unified Layer 1 Control Registry, Hardware I/O Scanner & Bidirectional WebUI/MIDI Sync.
 *
 * Register each knob, fader, encoder, button, or pad once to automatically expose
 * it across physical hardware (GPIO, ADC, MUX, dual MCP23017), USB-MIDI CC, and
 * the WebUI with O(1) lookup tables and loop-free bidirectional state sync.
 */

#define P4_MAX_CONTROLS      96
#define P4_CTRL_ID_SYS_REBOOT 65500U /*!< Standard SDK global Software Reset control (auto-registered in every synth) */

typedef enum {
    P4_CTRL_FADER = 0,      /*!< Linear/log fader slider */
    P4_CTRL_POT,            /*!< Rotary potentiometer dial */
    P4_CTRL_ENCODER,        /*!< Endless rotary encoder (relative delta + optional push) */
    P4_CTRL_PAD,            /*!< Velocity & pressure-sensitive pad (FSR / piezo / virtual) */
    P4_CTRL_BUTTON,         /*!< Momentary or toggle button with optional LED */
    P4_CTRL_PIANO,          /*!< Piano keybed descriptor */
    P4_CTRL_LED,            /*!< Standalone PWM/binary LED indicator */
} p4_ctrl_type_t;

typedef enum {
    P4_WIDGET_AUTO = 0,     /*!< Automatically choose Web UI widget from type + toggle */
    P4_WIDGET_SLIDER,       /*!< Linear fader / slider */
    P4_WIDGET_KNOB,         /*!< Rotary SVG knob */
    P4_WIDGET_SWITCH,       /*!< Latching toggle switch with LED */
    P4_WIDGET_BUTTON,       /*!< Momentary tactile push-button */
    P4_WIDGET_ENCODER,      /*!< Endless notched rotary encoder */
    P4_WIDGET_PAD,          /*!< Velocity / pressure-sensitive pad */
    P4_WIDGET_LED,          /*!< Read-only LED indicator */
} p4_widget_style_t;

typedef enum {
    P4_TAPER_LINEAR = 0,
    P4_TAPER_LOG,
    P4_TAPER_EXP,
} p4_taper_t;

typedef enum {
    P4_HW_NONE = 0,         /*!< Virtual / USB-MIDI only (no physical pin bound) */
    P4_HW_GPIO_BTN,         /*!< Direct debounced GPIO button (active-low with pullup) */
    P4_HW_ADC,              /*!< Direct ESP32-P4 ADC channel (pot or fader) */
    P4_HW_ADC_MUX,          /*!< Analog MUX channel (e.g. CD74HC4067) */
    P4_HW_ENCODER_GPIO,     /*!< Quadrature rotary encoder on GPIO A/B + optional push GPIO */
    P4_HW_FSR_PAD,          /*!< Pressure-sensitive FSR / Piezo pad on ADC channel */
    P4_HW_MCP23017_BTN,     /*!< Active-low button on I2C MCP23017 expander pin (0..15) */
    P4_HW_MCP23017_ENC,     /*!< Quadrature encoder on I2C MCP23017 expander pins A/B (0..15) */
    P4_HW_CUSTOM,           /*!< Custom developer hardware driver callback */
} p4_hw_type_t;

typedef struct {
    p4_hw_type_t type;
    int8_t gpio_a;          /*!< Primary GPIO (button, encoder A, or LED) */
    int8_t gpio_b;          /*!< Secondary GPIO (encoder B) */
    int8_t gpio_push;       /*!< Optional encoder push button GPIO (-1 if unused) */
    int8_t led_gpio;        /*!< Optional physical LED GPIO (-1 if unused) */
    int8_t adc_channel;     /*!< ADC channel for pots/faders/FSR pads (-1 if unused) */
    uint8_t mux_addr;       /*!< Analog MUX address (0..15) or MCP23017 7-bit I2C addr (0x20..0x27) */
    uint16_t threshold;     /*!< Trigger threshold for FSR/piezo pressure pads */
    uint16_t adc_min;       /*!< Optional calibrated 0% ADC raw value (0 = default 0) */
    uint16_t adc_max;       /*!< Optional calibrated 100% ADC raw value (0 = default 4095) */
    float (*custom_read)(uint16_t ctrl_id, void *ctx); /*!< Custom HW driver hook */
    void *custom_ctx;
} p4_hw_binding_t;

typedef struct {
    uint16_t id;            /*!< Unique control ID */
    p4_ctrl_type_t type;
    p4_widget_style_t widget; /*!< Explicit Web UI widget (P4_WIDGET_AUTO infers from type) */
    const char *group;      /*!< UI group/page name (e.g. "Osc", "Filter", "FX", "FM1") */
    const char *label;      /*!< Short display label */
    const char *unit;       /*!< Optional unit string (e.g. "Hz", "ms", "%") */
    float min;
    float max;
    float def;              /*!< Initial default value */
    p4_taper_t taper;
    int16_t midi_cc;        /*!< Bound MIDI CC (-1 if none) */
    int16_t midi_note;      /*!< Bound MIDI Note for pads/buttons (-1 if none) */
    bool pressure_sensitive;/*!< True for FSR/piezo pressure pads (poly aftertouch) */
    bool toggle;            /*!< True for toggle buttons, false for momentary */
    /* Optional explicit faceplate layout (0 = auto-grid in Web UI) */
    uint16_t panel_x;
    uint16_t panel_y;
    uint16_t panel_w;
    uint16_t panel_h;
    p4_hw_binding_t hw;     /*!< Optional physical hardware binding */
} p4_ctrl_desc_t;

typedef enum {
    P4_CTRL_SRC_INTERNAL = 0,
    P4_CTRL_SRC_HARDWARE,
    P4_CTRL_SRC_WEBUI,
    P4_CTRL_SRC_USB_MIDI,
} p4_ctrl_source_t;

typedef void (*p4_ctrl_change_cb_t)(uint16_t id, float value, p4_ctrl_source_t src, void *user_ctx);

/**
 * @brief Initialize the Layer 1 unified control surface registry & hardware I/O scanner.
 */
esp_err_t p4_controls_init(const char *synth_name, const char *layout_mode);

/**
 * @brief Register a control (works automatically on Web UI, USB-MIDI, and optional physical HW).
 */
esp_err_t p4_ctrl_register(const p4_ctrl_desc_t *desc);

/**
 * @brief Register a global listener invoked whenever any control changes from any source.
 */
void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx);

/**
 * @brief Start the Core 0 physical hardware I/O scanner (GPIO buttons, encoders, ADC, FSR pads).
 */
esp_err_t p4_controls_start_hw_scanner(void);

/**
 * @brief Update a control's normalized value (0..1 for continuous, 0/1 for buttons, delta for encoders).
 */
void p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src);

/**
 * @brief Get a control's current normalized value.
 */
float p4_ctrl_get_value(uint16_t id);

/**
 * @brief Update an ADC control's raw calibration endpoints at runtime (0 = default 0..4095).
 */
void p4_ctrl_set_adc_cal(uint16_t id, uint16_t adc_min, uint16_t adc_max);

/**
 * @brief Save calibrated 0%/100% raw ADC endpoints for an ADC1 channel to shared board NVS
 *        ("p4_hw_cal") and immediately apply to all controls bound to that channel.
 */
esp_err_t p4_hw_cal_save_adc(int8_t adc_channel, uint16_t adc_min, uint16_t adc_max);

/**
 * @brief Load calibrated 0%/100% raw ADC endpoints for an ADC1 channel from shared board NVS.
 * @return true if a valid calibration entry exists in NVS.
 */
bool p4_hw_cal_load_adc(int8_t adc_channel, uint16_t *out_min, uint16_t *out_max);

/**
 * @brief Clear all saved ADC calibrations from shared board NVS ("p4_hw_cal").
 */
esp_err_t p4_hw_cal_clear_all(void);

/**
 * @brief Read averaged raw 12-bit ADC value (0..4095) for an ADC1 channel (for calibration UIs).
 * @return Raw ADC reading (0..4095), or -1 on error.
 */
int p4_hw_adc_read_raw(int8_t adc_channel, uint8_t samples);

/**
 * @brief List all unique ADC1 channels currently bound via P4_HW_ADC controls.
 */
size_t p4_hw_adc_list_channels(int8_t *out_channels, size_t max_channels);

/**
 * @brief Set a control's LED brightness (0..255) — mirrors to physical LED GPIO AND Web UI!
 */
void p4_ctrl_set_led(uint16_t id, uint8_t level);

/**
 * @brief Route an incoming MIDI CC to any matching registered control.
 */
void p4_controls_handle_midi_cc(uint8_t cc, float norm_val);

/**
 * @brief Serialize all registered controls into a compact JSON schema for the Web UI.
 */
size_t p4_controls_serialize_schema(char *out_buf, size_t out_size);

/**
 * @brief Copy current LED state array (one byte per control slot) for Web UI sync.
 */
size_t p4_controls_get_leds(uint8_t *out_buf, size_t max_len);

/**
 * @brief Returns true if any control LED changed since last serialize; clears flag when serialized.
 */
bool p4_controls_leds_dirty(void);

/**
 * @brief Serialize current LED states as compact JSON {"type":"leds","m":[[id,lvl],...]}.
 */
size_t p4_controls_serialize_leds(char *out_buf, size_t out_size);

#ifdef __cplusplus
}
#endif
