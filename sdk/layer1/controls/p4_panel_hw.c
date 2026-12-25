#include "p4synth/p4_panel_hw.h"
#include "driver/gpio.h"
#include <string.h>
#include <math.h>

typedef struct {
    p4_panel_hw_config_t cfg;
    p4_panel_evt_cb_t    cb;
    void                *cb_ctx;
    bool                 inited;
    uint64_t             enc_last_us[P4_PANEL_NUM_ENCODERS];
    bool                 enc_push[P4_PANEL_NUM_ENCODERS];
    float                fader_val[P4_PANEL_NUM_FADERS];
    float                fader_target[P4_PANEL_NUM_FADERS];
    bool                 fader_caught[P4_PANEL_NUM_FADERS];
    bool                 httm_state[P4_PANEL_NUM_HTTM];
    uint64_t             httm_last_change_us[P4_PANEL_NUM_HTTM];
} panel_hw_state_t;

static panel_hw_state_t s_panel;

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static void emit_evt(p4_panel_evt_type_t type, uint8_t idx, float val)
{
    if (!s_panel.cb) return;
    p4_panel_event_t evt = {
        .type    = type,
        .index   = idx,
        .shifted = s_panel.httm_state[P4_HTTM_SHIFT],
        .value   = val,
    };
    s_panel.cb(&evt, s_panel.cb_ctx);
}

esp_err_t p4_panel_hw_init(const p4_panel_hw_config_t *cfg, p4_panel_evt_cb_t cb, void *user_ctx)
{
    memset(&s_panel, 0, sizeof(s_panel));
    p4_panel_hw_config_t c = P4_PANEL_HW_CONFIG_DEFAULT();
    if (cfg) c = *cfg;
    s_panel.cfg    = c;
    s_panel.cb     = cb;
    s_panel.cb_ctx = user_ctx;

    for (int i = 0; i < P4_PANEL_NUM_FADERS; i++) {
        s_panel.fader_caught[i] = true;
    }

    for (int i = 0; i < P4_PANEL_NUM_HTTM; i++) {
        int8_t pin = c.httm_gpio[i];
        if (pin >= 0) {
            gpio_config_t gc = {
                .pin_bit_mask = (1ULL << (uint32_t)pin),
                .mode         = GPIO_MODE_INPUT,
                .pull_up_en   = c.httm_active_high ? GPIO_PULLUP_DISABLE : GPIO_PULLUP_ENABLE,
                .pull_down_en = c.httm_active_high ? GPIO_PULLDOWN_ENABLE : GPIO_PULLDOWN_DISABLE,
                .intr_type    = GPIO_INTR_DISABLE,
            };
            gpio_config(&gc);
        }
    }

    s_panel.inited = true;
    return ESP_OK;
}

void p4_panel_hw_poll(uint64_t now_us)
{
    if (!s_panel.inited) return;

    const uint64_t debounce_us = 18000ULL; /* 18 ms capacitive debounce */
    for (int i = 0; i < P4_PANEL_NUM_HTTM; i++) {
        int8_t pin = s_panel.cfg.httm_gpio[i];
        if (pin < 0) continue;
        int lvl = gpio_get_level((gpio_num_t)pin);
        bool active = s_panel.cfg.httm_active_high ? (lvl != 0) : (lvl == 0);
        if (active != s_panel.httm_state[i] && (now_us - s_panel.httm_last_change_us[i]) >= debounce_us) {
            s_panel.httm_state[i] = active;
            s_panel.httm_last_change_us[i] = now_us;
            emit_evt(active ? P4_PANEL_EVT_HTTM_PRESS : P4_PANEL_EVT_HTTM_RELEASE,
                     (uint8_t)i, active ? 1.0f : 0.0f);
        }
    }
}

void p4_panel_hw_inject_encoder(uint8_t enc_idx, int8_t raw_delta, uint64_t now_us)
{
    if (!s_panel.inited || enc_idx >= P4_PANEL_NUM_ENCODERS || raw_delta == 0) return;

    float mult = 1.0f;
    if (s_panel.cfg.encoder_accel && s_panel.enc_last_us[enc_idx] > 0) {
        uint64_t dt = (now_us > s_panel.enc_last_us[enc_idx]) ? (now_us - s_panel.enc_last_us[enc_idx]) : 100000ULL;
        if (dt < 18000ULL)      mult = 4.0f; /* Very fast spin */
        else if (dt < 45000ULL) mult = 2.0f; /* Medium spin */
    }
    s_panel.enc_last_us[enc_idx] = now_us;
    emit_evt(P4_PANEL_EVT_ENC_TURN, enc_idx, (float)raw_delta * mult);
}

void p4_panel_hw_inject_enc_push(uint8_t enc_idx, bool pressed)
{
    if (!s_panel.inited || enc_idx >= P4_PANEL_NUM_ENCODERS) return;
    if (s_panel.enc_push[enc_idx] == pressed) return;
    s_panel.enc_push[enc_idx] = pressed;
    emit_evt(P4_PANEL_EVT_ENC_PUSH, enc_idx, pressed ? 1.0f : 0.0f);
}

void p4_panel_hw_set_fader_target(uint8_t fader_idx, float target_norm)
{
    if (!s_panel.inited || fader_idx >= P4_PANEL_NUM_FADERS) return;
    s_panel.fader_target[fader_idx] = clamp01(target_norm);
    if (s_panel.cfg.fader_pickup_mode) {
        s_panel.fader_caught[fader_idx] = (fabsf(s_panel.fader_val[fader_idx] - s_panel.fader_target[fader_idx]) < 0.03f);
    } else {
        s_panel.fader_caught[fader_idx] = true;
    }
}

void p4_panel_hw_inject_fader(uint8_t fader_idx, float raw_norm)
{
    if (!s_panel.inited || fader_idx >= P4_PANEL_NUM_FADERS) return;
    raw_norm = clamp01(raw_norm);
    /* 1-pole smoothing + 0.4% ADC jitter deadband */
    float smoothed = 0.75f * s_panel.fader_val[fader_idx] + 0.25f * raw_norm;
    if (fabsf(smoothed - s_panel.fader_val[fader_idx]) < 0.004f) return;
    s_panel.fader_val[fader_idx] = smoothed;

    if (!s_panel.fader_caught[fader_idx]) {
        if (fabsf(smoothed - s_panel.fader_target[fader_idx]) <= 0.035f) {
            s_panel.fader_caught[fader_idx] = true;
        } else {
            return;
        }
    }
    emit_evt(P4_PANEL_EVT_FADER_MOVE, fader_idx, smoothed);
}

bool p4_panel_hw_is_shifted(void)
{
    return s_panel.httm_state[P4_HTTM_SHIFT];
}
