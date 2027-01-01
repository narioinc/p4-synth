#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_panel_hw.h
 * @brief Unified P4-1 Enclosure Control Surface Driver (10x EC11 + 2x Faders + 5x HTTM Touch).
 *
 * Wraps the P4-1 enclosure hardware (2x DFRobot Gravity MCP23017 I2C expanders
 * for 10x EC11 rotary encoders + push switches, 2x 92 mm ADC slide faders with
 * pickup/catch mode and deadband filtering, and 5x v2 HTTM capacitive touch
 * transport buttons: PLAY, PAUSE, REC, MUTE, SHIFT with shift-layer combos) into
 * one clean, debounced, velocity-accelerated event API.
 */

#define P4_PANEL_NUM_ENCODERS 10
#define P4_PANEL_NUM_FADERS   2
#define P4_PANEL_NUM_HTTM     5

typedef enum {
    P4_HTTM_PLAY  = 0,
    P4_HTTM_PAUSE = 1,
    P4_HTTM_REC   = 2,
    P4_HTTM_MUTE  = 3,
    P4_HTTM_SHIFT = 4,
} p4_httm_btn_t;

typedef enum {
    P4_PANEL_EVT_ENC_TURN = 0,   /*!< Encoder turned (value = accelerated signed detent delta) */
    P4_PANEL_EVT_ENC_PUSH,       /*!< Encoder push switch pressed (value = 1) or released (0) */
    P4_PANEL_EVT_FADER_MOVE,     /*!< Slide fader moved (value = normalized [0.0 .. 1.0]) */
    P4_PANEL_EVT_HTTM_PRESS,     /*!< HTTM capacitive touch button pressed (value = 1) */
    P4_PANEL_EVT_HTTM_RELEASE,   /*!< HTTM capacitive touch button released (value = 0) */
} p4_panel_evt_type_t;

typedef struct {
    p4_panel_evt_type_t type;
    uint8_t             index;   /*!< Encoder [0..9], Fader [0..1], or p4_httm_btn_t [0..4] */
    bool                shifted; /*!< True when HTTM SHIFT button is held during this event */
    float               value;   /*!< Signed delta (encoders), 0..1 (faders), or 0/1 (buttons) */
} p4_panel_event_t;

typedef void (*p4_panel_evt_cb_t)(const p4_panel_event_t *evt, void *user_ctx);

typedef struct {
    uint8_t mcp_addr_0;                         /*!< First MCP23017 I2C address (default 0x20; auto-falls back to 0x27) */
    uint8_t mcp_addr_1;                         /*!< Second MCP23017 I2C address (default 0x21; auto-falls back to 0x26) */
    int8_t  mcp_int_gpio[2];                    /*!< ESP32-P4 GPIOs for MCP1/MCP2 IA interrupts (default {2, 3}; -1 = poll) */
    int8_t  fader_adc_ch[P4_PANEL_NUM_FADERS];  /*!< ESP32-P4 ADC channels for Fader 1 & 2 (-1 = disabled) */
    int8_t  httm_gpio[P4_PANEL_NUM_HTTM];       /*!< GPIOs for PLAY, PAUSE, REC, MUTE, SHIFT (-1 = disabled) */
    bool    httm_active_high;                   /*!< HTTM modules output HIGH on touch by default (true) */
    bool    fader_pickup_mode;                  /*!< Enable soft-takeover pickup/catch when switching pages */
    bool    encoder_accel;                      /*!< Enable velocity acceleration on fast EC11 turns */
} p4_panel_hw_config_t;

#define P4_PANEL_HW_CONFIG_DEFAULT() {            \
    .mcp_addr_0 = 0x20,                           \
    .mcp_addr_1 = 0x21,                           \
    .mcp_int_gpio = { 2, 3 },                     \
    .fader_adc_ch = { -1, -1 },                   \
    .httm_gpio = { -1, -1, -1, -1, -1 },          \
    .httm_active_high = true,                     \
    .fader_pickup_mode = true,                    \
    .encoder_accel = true,                        \
}

/**
 * @brief Initialize the P4-1 physical panel state, GPIO inputs for HTTM buttons, and pickup filters.
 */
esp_err_t p4_panel_hw_init(const p4_panel_hw_config_t *cfg, p4_panel_evt_cb_t cb, void *user_ctx);

/**
 * @brief Poll HTTM GPIOs (and feed encoder/fader readings) from a 100-200 Hz control task.
 */
void p4_panel_hw_poll(uint64_t now_us);

/**
 * @brief Feed a raw quadrature encoder detent (+1 / -1) with optional velocity acceleration.
 */
void p4_panel_hw_inject_encoder(uint8_t enc_idx, int8_t raw_delta, uint64_t now_us);

/**
 * @brief Feed an encoder push-switch transition.
 */
void p4_panel_hw_inject_enc_push(uint8_t enc_idx, bool pressed);

/**
 * @brief Feed a raw normalized fader reading [0.0 .. 1.0] (applies deadband + pickup/catch).
 */
void p4_panel_hw_inject_fader(uint8_t fader_idx, float raw_norm);

/**
 * @brief Set the logical target value for a fader (e.g. after switching pages) to arm pickup/catch mode.
 */
void p4_panel_hw_set_fader_target(uint8_t fader_idx, float target_norm);

/**
 * @brief Query whether the HTTM SHIFT touch button is currently held.
 */
bool p4_panel_hw_is_shifted(void);

#ifdef __cplusplus
}
#endif
