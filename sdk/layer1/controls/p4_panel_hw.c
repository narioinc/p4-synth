#include "p4synth/p4_panel_hw.h"
#include "es8311_codec.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "esp_log.h"
#include <string.h>
#include <math.h>

static const char *TAG = "p4_panel_hw";

/* MCP23017 registers (IOCON.BANK = 0) */
#define MCP_REG_IODIRA     0x00
#define MCP_REG_IODIRB     0x01
#define MCP_REG_GPINTENA   0x04
#define MCP_REG_GPINTENB   0x05
#define MCP_REG_INTCONA    0x08
#define MCP_REG_INTCONB    0x09
#define MCP_REG_IOCON      0x0A
#define MCP_REG_GPPUA      0x0C
#define MCP_REG_GPPUB      0x0D
#define MCP_REG_INTCAPA    0x10
#define MCP_REG_GPIOA      0x12

/* IOCON: MIRROR (bit 6, ORs Port A+B onto IA) | ODR (bit 2, active-low open-drain) */
#define MCP_IOCON_MIRROR_ODR 0x44

#define MCP_NOTIFY_0       (1U << 0)
#define MCP_NOTIFY_1       (1U << 1)
#define ENC_KEY_DEBOUNCE_US 20000ULL

/* P4-One Wiring Table (docs/docs/hardware/wiring-p4-one.md)
 * Bit index: 0..7 = PA0..PA7, 8..15 = PB0..PB7
 */
typedef struct {
    uint8_t ab_mcp;   /* 0 = MCP1, 1 = MCP2 */
    uint8_t s1_bit;
    uint8_t s2_bit;
    uint8_t key_mcp;  /* 1 = MCP2 */
    uint8_t key_bit;
} panel_enc_map_t;

static const panel_enc_map_t s_enc_map[P4_PANEL_NUM_ENCODERS] = {
    /* ENC 1..4: Bottom row under 7" display */
    { 0,  0,  1, 1,  4 },  /* ENC 1: MCP1 PA0/PA1, MCP2 PA4 */
    { 0,  2,  3, 1,  5 },  /* ENC 2: MCP1 PA2/PA3, MCP2 PA5 */
    { 0,  4,  5, 1,  6 },  /* ENC 3: MCP1 PA4/PA5, MCP2 PA6 */
    { 0,  6,  7, 1,  7 },  /* ENC 4: MCP1 PA6/PA7, MCP2 PA7 */
    /* ENC 5..10: Left 2x3 matrix next to faders */
    { 0,  8,  9, 1,  8 },  /* ENC 5: MCP1 PB0/PB1, MCP2 PB0 */
    { 0, 10, 11, 1,  9 },  /* ENC 6: MCP1 PB2/PB3, MCP2 PB1 */
    { 0, 12, 13, 1, 10 },  /* ENC 7: MCP1 PB4/PB5, MCP2 PB2 */
    { 0, 14, 15, 1, 11 },  /* ENC 8: MCP1 PB6/PB7, MCP2 PB3 */
    { 1,  0,  1, 1, 12 },  /* ENC 9: MCP2 PA0/PA1, MCP2 PB4 */
    { 1,  2,  3, 1, 13 },  /* ENC10: MCP2 PA2/PA3, MCP2 PB5 */
};

static const int8_t s_quad_lut[16] = {
     0, -1,  1,  0,
     1,  0,  0, -1,
    -1,  0,  0,  1,
     0,  1, -1,  0
};

typedef struct {
    p4_panel_hw_config_t    cfg;
    p4_panel_evt_cb_t       cb;
    void                   *cb_ctx;
    bool                    inited;
    uint64_t                enc_last_us[P4_PANEL_NUM_ENCODERS];
    uint64_t                enc_edge_last_us[P4_PANEL_NUM_ENCODERS];
    bool                    enc_push[P4_PANEL_NUM_ENCODERS];
    uint8_t                 enc_last_ab[P4_PANEL_NUM_ENCODERS];
    int8_t                  enc_sub[P4_PANEL_NUM_ENCODERS];
    uint64_t                enc_key_last_us[P4_PANEL_NUM_ENCODERS];
    float                   fader_val[P4_PANEL_NUM_FADERS];
    float                   fader_target[P4_PANEL_NUM_FADERS];
    bool                    fader_caught[P4_PANEL_NUM_FADERS];
    bool                    httm_state[P4_PANEL_NUM_HTTM];
    uint64_t                httm_last_change_us[P4_PANEL_NUM_HTTM];
    /* Dual MCP23017 interrupt-driven scanner state */
    i2c_master_dev_handle_t mcp_dev[2];
    uint8_t                 mcp_addr[2];
    uint16_t                mcp_val[2];
    bool                    mcp_irq_enabled[2];
    TaskHandle_t            mcp_task;
} panel_hw_state_t;

static panel_hw_state_t s_panel;

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static inline uint8_t bit16(uint16_t w, uint8_t b)
{
    return (uint8_t)((w >> b) & 1U);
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

static esp_err_t mcp_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(dev, buf, sizeof(buf), 25);
}

static esp_err_t mcp_read_16(i2c_master_dev_handle_t dev, uint8_t start_reg, uint16_t *out_ab)
{
    uint8_t buf[2] = { 0xFF, 0xFF };
    esp_err_t err = i2c_master_transmit_receive(dev, &start_reg, 1, buf, 2, 25);
    if (err == ESP_OK) {
        *out_ab = (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
    }
    return err;
}

static void IRAM_ATTR panel_mcp_isr(void *arg)
{
    uint32_t idx = (uint32_t)(uintptr_t)arg;
    BaseType_t hp_woken = pdFALSE;
    if (s_panel.mcp_task) {
        xTaskNotifyFromISR(s_panel.mcp_task, (1U << idx), eSetBits, &hp_woken);
    }
    if (hp_woken) {
        portYIELD_FROM_ISR();
    }
}

static i2c_master_dev_handle_t panel_mcp_probe_init(i2c_master_bus_handle_t bus,
                                                    uint8_t preferred_addr,
                                                    uint8_t fallback_addr,
                                                    uint8_t *out_addr,
                                                    uint16_t *out_val)
{
    uint8_t candidates[2] = { preferred_addr, fallback_addr };
    uint8_t chosen = 0;

    for (int i = 0; i < 2; i++) {
        uint8_t a = candidates[i];
        if (a < 0x20 || a > 0x27) continue;
        if (i == 1 && a == candidates[0]) continue;
        if (i2c_master_probe(bus, a, 25) == ESP_OK) {
            chosen = a;
            break;
        }
    }
    if (chosen == 0) {
        *out_addr = 0;
        *out_val  = 0xFFFF;
        return NULL;
    }

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = chosen,
        .scl_speed_hz    = 400000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(bus, &dcfg, &dev) != ESP_OK) {
        *out_addr = 0;
        *out_val  = 0xFFFF;
        return NULL;
    }

    /* Configure all 16 pins as inputs + 100k pull-ups + mirrored open-drain IA interrupt */
    mcp_write_reg(dev, MCP_REG_IODIRA,   0xFF);
    mcp_write_reg(dev, MCP_REG_IODIRB,   0xFF);
    mcp_write_reg(dev, MCP_REG_GPPUA,    0xFF);
    mcp_write_reg(dev, MCP_REG_GPPUB,    0xFF);
    mcp_write_reg(dev, MCP_REG_IOCON,    MCP_IOCON_MIRROR_ODR);
    mcp_write_reg(dev, MCP_REG_INTCONA,  0x00);
    mcp_write_reg(dev, MCP_REG_INTCONB,  0x00);
    mcp_write_reg(dev, MCP_REG_GPINTENA, 0xFF);
    mcp_write_reg(dev, MCP_REG_GPINTENB, 0xFF);

    /* Clear any latched interrupt and read initial state */
    uint16_t dummy = 0xFFFF, val = 0xFFFF;
    mcp_read_16(dev, MCP_REG_INTCAPA, &dummy);
    mcp_read_16(dev, MCP_REG_GPIOA,   &val);

    *out_addr = chosen;
    *out_val  = val;
    return dev;
}

static void panel_mcp_task(void *arg)
{
    (void)arg;
    bool any_poll = (s_panel.mcp_dev[0] && !s_panel.mcp_irq_enabled[0]) ||
                    (s_panel.mcp_dev[1] && !s_panel.mcp_irq_enabled[1]);
    TickType_t wait_ticks = any_poll ? pdMS_TO_TICKS(4) : portMAX_DELAY;

    while (1) {
        uint32_t mask = 0;
        xTaskNotifyWait(0, 0xFFFFFFFFU, &mask, wait_ticks);

        /* Catch level-low on IA (in case a second edge arrived while reading I2C) or poll fallback */
        for (int c = 0; c < 2; c++) {
            if (!s_panel.mcp_dev[c]) continue;
            if (s_panel.mcp_irq_enabled[c]) {
                if (gpio_get_level((gpio_num_t)s_panel.cfg.mcp_int_gpio[c]) == 0) {
                    mask |= (1U << c);
                }
            } else {
                mask |= (1U << c);
            }
        }
        if (mask == 0) continue;

        uint64_t now_us = (uint64_t)esp_timer_get_time();

        if ((mask & MCP_NOTIFY_0) && s_panel.mcp_dev[0]) {
            mcp_read_16(s_panel.mcp_dev[0], MCP_REG_GPIOA, &s_panel.mcp_val[0]);
        }
        if ((mask & MCP_NOTIFY_1) && s_panel.mcp_dev[1]) {
            mcp_read_16(s_panel.mcp_dev[1], MCP_REG_GPIOA, &s_panel.mcp_val[1]);
        }

        for (int i = 0; i < P4_PANEL_NUM_ENCODERS; i++) {
            const panel_enc_map_t *m = &s_enc_map[i];

            /* 1. Quadrature S1/S2 decode (4 Gray-code transitions = 1 detent) */
            if ((mask & (1U << m->ab_mcp)) && s_panel.mcp_dev[m->ab_mcp]) {
                uint8_t s1 = bit16(s_panel.mcp_val[m->ab_mcp], m->s1_bit);
                uint8_t s2 = bit16(s_panel.mcp_val[m->ab_mcp], m->s2_bit);
                uint8_t ab = (uint8_t)((s1 << 1) | s2);
                if (ab != s_panel.enc_last_ab[i]) {
                    s_panel.enc_edge_last_us[i] = now_us;
                    uint8_t trans = (uint8_t)(((s_panel.enc_last_ab[i] & 0x03U) << 2) | ab);
                    int8_t delta = s_quad_lut[trans];
                    s_panel.enc_last_ab[i] = ab;
                    if (delta != 0) {
                        s_panel.enc_sub[i] += delta;
                        if (s_panel.enc_sub[i] >= 4 || s_panel.enc_sub[i] <= -4) {
                            int8_t click = (s_panel.enc_sub[i] > 0) ? 1 : -1;
                            s_panel.enc_sub[i] = 0;
                            p4_panel_hw_inject_encoder((uint8_t)i, click, now_us);
                        }
                    }
                }
            }

            /* 2. Push-switch KEY decode (active-low, 20 ms debounce + 150 ms spin lockout) */
            if ((mask & (1U << m->key_mcp)) && s_panel.mcp_dev[m->key_mcp]) {
                bool pressed = (bit16(s_panel.mcp_val[m->key_mcp], m->key_bit) == 0);
                if (pressed && (now_us - s_panel.enc_edge_last_us[i]) < 150000ULL) {
                    continue;
                }
                if (pressed != s_panel.enc_push[i] &&
                    (now_us - s_panel.enc_key_last_us[i]) >= ENC_KEY_DEBOUNCE_US) {
                    s_panel.enc_key_last_us[i] = now_us;
                    p4_panel_hw_inject_enc_push((uint8_t)i, pressed);
                }
            }
        }
    }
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

    /* Probe dual MCP23017s on shared I2C0 bus (supports both 0x20/0x21 and DFR0626 0x27/0x26) */
    i2c_master_bus_handle_t bus = p4_board_get_i2c_bus();
    if (bus) {
        s_panel.mcp_dev[0] = panel_mcp_probe_init(bus, c.mcp_addr_0, 0x27,
                                                  &s_panel.mcp_addr[0], &s_panel.mcp_val[0]);
        s_panel.mcp_dev[1] = panel_mcp_probe_init(bus, c.mcp_addr_1, 0x26,
                                                  &s_panel.mcp_addr[1], &s_panel.mcp_val[1]);

        if (s_panel.mcp_dev[0] || s_panel.mcp_dev[1]) {
            /* Seed initial encoder states so no spurious events fire at boot */
            for (int i = 0; i < P4_PANEL_NUM_ENCODERS; i++) {
                const panel_enc_map_t *m = &s_enc_map[i];
                uint8_t s1 = bit16(s_panel.mcp_val[m->ab_mcp], m->s1_bit);
                uint8_t s2 = bit16(s_panel.mcp_val[m->ab_mcp], m->s2_bit);
                s_panel.enc_last_ab[i] = (uint8_t)((s1 << 1) | s2);
                s_panel.enc_push[i]    = (bit16(s_panel.mcp_val[m->key_mcp], m->key_bit) == 0);
            }

            /* Configure optional IA falling-edge interrupts (zero idle I2C polling) */
            esp_err_t isr_err = gpio_install_isr_service(0);
            if (isr_err == ESP_OK || isr_err == ESP_ERR_INVALID_STATE) {
                for (int idx = 0; idx < 2; idx++) {
                    int8_t int_pin = c.mcp_int_gpio[idx];
                    if (s_panel.mcp_dev[idx] && int_pin >= 0) {
                        gpio_config_t ic = {
                            .pin_bit_mask = (1ULL << (uint32_t)int_pin),
                            .mode         = GPIO_MODE_INPUT,
                            .pull_up_en   = GPIO_PULLUP_ENABLE,
                            .pull_down_en = GPIO_PULLDOWN_DISABLE,
                            .intr_type    = GPIO_INTR_NEGEDGE,
                        };
                        if (gpio_config(&ic) == ESP_OK &&
                            gpio_isr_handler_add((gpio_num_t)int_pin, panel_mcp_isr, (void *)(uintptr_t)idx) == ESP_OK) {
                            s_panel.mcp_irq_enabled[idx] = true;
                        }
                    }
                }
            }

            xTaskCreatePinnedToCore(panel_mcp_task, "p4_panel_mcp", 3072, NULL, 5, &s_panel.mcp_task, 0);
            ESP_LOGI(TAG, "10x EC11 panel ready: MCP1=0x%02X(IRQ=%s/G%d) MCP2=0x%02X(IRQ=%s/G%d)",
                     s_panel.mcp_addr[0], s_panel.mcp_irq_enabled[0] ? "ON" : "POLL", c.mcp_int_gpio[0],
                     s_panel.mcp_addr[1], s_panel.mcp_irq_enabled[1] ? "ON" : "POLL", c.mcp_int_gpio[1]);
        } else {
            ESP_LOGI(TAG, "No MCP23017 panel expanders detected on I2C0 (touch/MIDI mode)");
        }
    }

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
