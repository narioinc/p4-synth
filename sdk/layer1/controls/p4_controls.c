#include "p4synth/p4_controls.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_sdio_link.h"
#include "es8311_codec.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "nvs.h"

#define P4_HW_CAL_NVS_NS "p4_hw_cal"

static const char *TAG = "p4_controls";

typedef struct {
    p4_ctrl_desc_t desc;
    float value;
    uint8_t led_level;
    /* Hardware debounce / quadrature / ADC smoothing state */
    uint8_t hw_last_state;
    uint8_t hw_debounce;
    float   hw_adc_smooth;
    float   hw_adc_last_sent;
    bool    hw_adc_primed;
    bool    hw_pad_active;
} ctrl_slot_t;

#define P4_CTRL_ID_LUT_SIZE 512

static ctrl_slot_t s_slots[P4_MAX_CONTROLS];
static size_t s_count = 0;
static int16_t s_id_lut[P4_CTRL_ID_LUT_SIZE];   /* O(1) id -> slot index (-1 = unmapped) */
static int16_t s_cc_lut[128];                   /* O(1) CC -> slot index (-1 = none, -2 = multi) */
static int16_t s_cc_msb_raw[32];                /* Optional 14-bit CC MSB cache (-1 = unused) */
static char s_synth_name[48] = "P4-1 Synth";
static char s_layout_mode[24] = "layer1_dynamic";
static p4_ctrl_change_cb_t s_cb = NULL;
static void *s_cb_ctx = NULL;
static bool s_hw_scanner_started = false;
static volatile bool s_leds_dirty = false;
static adc_oneshot_unit_handle_t s_adc1 = NULL;

/* Dual MCP23017 I2C expander cache for P4-One hardware console (0x20..0x27, up to 4 chips) */
#define P4_MCP_MAX_CHIPS 4
typedef struct {
    uint8_t addr;
    i2c_master_dev_handle_t dev;
    uint16_t gpio_state;
    bool ok;
} mcp23017_chip_t;

static mcp23017_chip_t s_mcp_chips[P4_MCP_MAX_CHIPS];
static int s_mcp_count = 0;

static int mcp23017_ensure_chip(uint8_t addr)
{
    if (addr < 0x20 || addr > 0x27) addr = 0x20;
    for (int i = 0; i < s_mcp_count; i++) {
        if (s_mcp_chips[i].addr == addr) return i;
    }
    if (s_mcp_count >= P4_MCP_MAX_CHIPS) return -1;
    i2c_master_bus_handle_t bus = p4_board_get_i2c_bus();
    if (!bus) return -1;
    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = 400000,
    };
    i2c_master_dev_handle_t dev = NULL;
    if (i2c_master_bus_add_device(bus, &dcfg, &dev) != ESP_OK) return -1;
    /* Configure all 16 pins as inputs with 100k internal pull-ups enabled (IODIRA/B=0xFF, GPPUA/B=0xFF) */
    uint8_t iodir[3] = { 0x00, 0xFF, 0xFF };
    uint8_t gppu[3]  = { 0x0C, 0xFF, 0xFF };
    bool ok = (i2c_master_transmit(dev, iodir, sizeof(iodir), 20) == ESP_OK) &&
              (i2c_master_transmit(dev, gppu,  sizeof(gppu),  20) == ESP_OK);
    int idx = s_mcp_count++;
    s_mcp_chips[idx] = (mcp23017_chip_t){ .addr = addr, .dev = dev, .gpio_state = 0xFFFF, .ok = ok };
    ESP_LOGI(TAG, "MCP23017 @ 0x%02X %s", addr, ok ? "initialized (16-bit input+pullup)" : "not responding");
    return idx;
}

static void mcp23017_poll_all(void)
{
    uint8_t reg = 0x12; /* GPIOA (followed sequentially by GPIOB at 0x13) */
    for (int i = 0; i < s_mcp_count; i++) {
        if (!s_mcp_chips[i].dev || !s_mcp_chips[i].ok) continue;
        uint8_t ab[2] = { 0xFF, 0xFF };
        if (i2c_master_transmit_receive(s_mcp_chips[i].dev, &reg, 1, ab, 2, 10) == ESP_OK) {
            s_mcp_chips[i].gpio_state = (uint16_t)ab[0] | ((uint16_t)ab[1] << 8);
        }
    }
}

static inline uint8_t mcp23017_get_bit(uint8_t addr, int8_t pin)
{
    if (pin < 0 || pin > 15) return 1;
    for (int i = 0; i < s_mcp_count; i++) {
        if (s_mcp_chips[i].addr == addr) {
            return (uint8_t)((s_mcp_chips[i].gpio_state >> pin) & 1U);
        }
    }
    return 1;
}

static inline int find_slot(uint16_t id)
{
    if (id < P4_CTRL_ID_LUT_SIZE) {
        return (int)s_id_lut[id];
    }
    for (size_t i = 0; i < s_count; i++) {
        if (s_slots[i].desc.id == id) return (int)i;
    }
    return -1;
}

static const char *type_to_str(p4_ctrl_type_t t)
{
    switch (t) {
        case P4_CTRL_FADER:   return "fader";
        case P4_CTRL_POT:     return "pot";
        case P4_CTRL_ENCODER: return "encoder";
        case P4_CTRL_PAD:     return "pad";
        case P4_CTRL_BUTTON:  return "button";
        case P4_CTRL_PIANO:   return "piano";
        case P4_CTRL_LED:     return "led";
        default:              return "fader";
    }
}

static const char *widget_to_str(const p4_ctrl_desc_t *d)
{
    switch (d->widget) {
        case P4_WIDGET_SLIDER:  return "slider";
        case P4_WIDGET_KNOB:    return "knob";
        case P4_WIDGET_SWITCH:  return "switch";
        case P4_WIDGET_BUTTON:  return "button";
        case P4_WIDGET_ENCODER: return "encoder";
        case P4_WIDGET_PAD:     return "pad";
        case P4_WIDGET_LED:     return "led";
        case P4_WIDGET_AUTO:
        default:
            break;
    }
    switch (d->type) {
        case P4_CTRL_FADER:   return "slider";
        case P4_CTRL_POT:     return "knob";
        case P4_CTRL_ENCODER: return "encoder";
        case P4_CTRL_PAD:     return "pad";
        case P4_CTRL_BUTTON:  return d->toggle ? "switch" : "button";
        case P4_CTRL_LED:     return "led";
        default:              return "slider";
    }
}

esp_err_t p4_controls_init(const char *synth_name, const char *layout_mode)
{
    memset(s_slots, 0, sizeof(s_slots));
    s_count = 0;
    for (int i = 0; i < P4_CTRL_ID_LUT_SIZE; i++) s_id_lut[i] = -1;
    for (int i = 0; i < 128; i++) s_cc_lut[i] = -1;
    for (int i = 0; i < 32; i++)  s_cc_msb_raw[i] = -1;
    if (synth_name) snprintf(s_synth_name, sizeof(s_synth_name), "%.47s", synth_name);
    if (layout_mode) snprintf(s_layout_mode, sizeof(s_layout_mode), "%.23s", layout_mode);

    /* Auto-register mandatory global Software Reset control in every Layer 1 synth */
    static const p4_ctrl_desc_t sys_reboot = {
        .id = P4_CTRL_ID_SYS_REBOOT,
        .type = P4_CTRL_BUTTON,
        .widget = P4_WIDGET_BUTTON,
        .group = "Settings",
        .label = "REBOOT",
        .def = 0.0f,
        .midi_cc = -1,
        .midi_note = -1,
    };
    p4_ctrl_register(&sys_reboot);

    ESP_LOGI(TAG, "Control Surface initialized (synth='%s', mode='%s')", s_synth_name, s_layout_mode);
    return ESP_OK;
}

static uint8_t s_adc1_ch_mask = 0;
static SemaphoreHandle_t s_adc_mutex = NULL;
static bool     s_cal_cache_init = false;
static uint8_t  s_cal_valid_mask = 0;
static uint16_t s_cal_min_cache[8];
static uint16_t s_cal_max_cache[8];

static inline void adc_lock(void)
{
    if (!s_adc_mutex) s_adc_mutex = xSemaphoreCreateMutex();
    if (s_adc_mutex) xSemaphoreTake(s_adc_mutex, portMAX_DELAY);
}

static inline void adc_unlock(void)
{
    if (s_adc_mutex) xSemaphoreGive(s_adc_mutex);
}

static bool ensure_adc1_channel_locked(int8_t adc_channel)
{
    if (adc_channel < 0 || adc_channel > 7) return false;
    if (!s_adc1) {
        adc_oneshot_unit_init_cfg_t init_cfg = {
            .unit_id = ADC_UNIT_1,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };
        if (adc_oneshot_new_unit(&init_cfg, &s_adc1) != ESP_OK) {
            s_adc1 = NULL;
            return false;
        }
    }
    uint8_t bit = (uint8_t)(1u << (unsigned)adc_channel);
    if (!(s_adc1_ch_mask & bit)) {
        adc_oneshot_chan_cfg_t ch_cfg = {
            .atten = ADC_ATTEN_DB_12,
            .bitwidth = ADC_BITWIDTH_DEFAULT,
        };
        if (adc_oneshot_config_channel(s_adc1, (adc_channel_t)adc_channel, &ch_cfg) != ESP_OK) {
            return false;
        }
        s_adc1_ch_mask |= bit;
    }
    return true;
}

static bool ensure_adc1_channel(int8_t adc_channel)
{
    adc_lock();
    bool ok = ensure_adc1_channel_locked(adc_channel);
    adc_unlock();
    return ok;
}

static esp_err_t adc1_read_safe(int8_t adc_channel, int *out_raw)
{
    adc_lock();
    esp_err_t err = (s_adc1 && adc_channel >= 0)
        ? adc_oneshot_read(s_adc1, (adc_channel_t)adc_channel, out_raw)
        : ESP_ERR_INVALID_STATE;
    adc_unlock();
    return err;
}

static void init_hw_pin(const p4_hw_binding_t *hw)
{
    if (!hw || hw->type == P4_HW_NONE) return;

    if (hw->type == P4_HW_GPIO_BTN && hw->gpio_a >= 0) {
        gpio_config_t io = {
            .pin_bit_mask = (1ULL << hw->gpio_a),
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
    } else if (hw->type == P4_HW_ENCODER_GPIO && hw->gpio_a >= 0 && hw->gpio_b >= 0) {
        uint64_t mask = (1ULL << hw->gpio_a) | (1ULL << hw->gpio_b);
        if (hw->gpio_push >= 0) mask |= (1ULL << hw->gpio_push);
        gpio_config_t io = {
            .pin_bit_mask = mask,
            .mode = GPIO_MODE_INPUT,
            .pull_up_en = GPIO_PULLUP_ENABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
    } else if (hw->type == P4_HW_MCP23017_BTN || hw->type == P4_HW_MCP23017_ENC) {
        mcp23017_ensure_chip(hw->mux_addr ? hw->mux_addr : 0x20);
    } else if ((hw->type == P4_HW_ADC || hw->type == P4_HW_FSR_PAD) && hw->adc_channel >= 0) {
        ensure_adc1_channel(hw->adc_channel);
    }

    if (hw->led_gpio >= 0) {
        gpio_config_t led = {
            .pin_bit_mask = (1ULL << hw->led_gpio),
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        gpio_config(&led);
        gpio_set_level((gpio_num_t)hw->led_gpio, 0);
    }
}

esp_err_t p4_ctrl_register(const p4_ctrl_desc_t *desc)
{
    if (!desc || s_count >= P4_MAX_CONTROLS) {
        return ESP_ERR_NO_MEM;
    }
    int16_t idx = (int16_t)s_count++;
    ctrl_slot_t *slot = &s_slots[idx];
    memset(slot, 0, sizeof(*slot));
    slot->desc = *desc;
    slot->value = desc->def;
    if (desc->id < P4_CTRL_ID_LUT_SIZE) {
        s_id_lut[desc->id] = idx;
    }
    if (desc->midi_cc >= 0 && desc->midi_cc < 128) {
        s_cc_lut[desc->midi_cc] = (s_cc_lut[desc->midi_cc] == -1) ? idx : -2;
    }
    init_hw_pin(&desc->hw);
    if (slot->desc.hw.type == P4_HW_ADC && slot->desc.hw.adc_channel >= 0) {
        uint16_t cal_min = 0, cal_max = 0;
        if (p4_hw_cal_load_adc(slot->desc.hw.adc_channel, &cal_min, &cal_max)) {
            slot->desc.hw.adc_min = cal_min;
            slot->desc.hw.adc_max = cal_max;
        }
    }
    return ESP_OK;
}

void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx)
{
    s_cb = cb;
    s_cb_ctx = user_ctx;
}

void p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src)
{
    if (id == P4_CTRL_ID_SYS_REBOOT) {
        if (value > 0.5f) {
            p4_ota_reboot();
        }
        return;
    }
    int idx = find_slot(id);
    if (idx < 0) return;

    ctrl_slot_t *slot = &s_slots[idx];
    if (slot->desc.type != P4_CTRL_ENCODER) {
        if (value < 0.0f) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
        /* Suppress redundant duplicate updates (eliminates MIDI/ADC jitter flooding DSP & SDIO) */
        if ((slot->desc.type == P4_CTRL_POT || slot->desc.type == P4_CTRL_FADER) &&
            fabsf(value - slot->value) < 1e-4f && value > 0.0f && value < 1.0f) {
            return;
        }
    }
    slot->value = value;

    /* Forward lock-free to Core 1 DSP */
    p4_event_t ev = {
        .type = P4_EVT_CTRL_VALUE,
        .channel = 0,
        .id = id,
        .value = value,
        .sample_offset = 0,
    };
    p4_audio_post_event(&ev);

    if (s_cb) {
        s_cb(id, value, src, s_cb_ctx);
    }

    /* Single source of truth for bidirectional sync: mirror HW, USB-MIDI & internal preset changes to Web UI */
    if (src != P4_CTRL_SRC_WEBUI && p4_sdio_link_is_online()) {
        p4_sdio_link_send_ctrl(id, value);
    }
}

float p4_ctrl_get_value(uint16_t id)
{
    int idx = find_slot(id);
    return (idx >= 0) ? s_slots[idx].value : 0.0f;
}

void p4_ctrl_set_adc_cal(uint16_t id, uint16_t adc_min, uint16_t adc_max)
{
    int idx = find_slot(id);
    if (idx < 0) return;
    s_slots[idx].desc.hw.adc_min = adc_min;
    s_slots[idx].desc.hw.adc_max = adc_max;
}

bool p4_hw_cal_load_adc(int8_t adc_channel, uint16_t *out_min, uint16_t *out_max)
{
    if (adc_channel < 0 || adc_channel > 7) return false;
    if (!s_cal_cache_init) {
        s_cal_cache_init = true;
        s_cal_valid_mask = 0;
        nvs_handle_t h;
        if (nvs_open(P4_HW_CAL_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
            for (int ch = 0; ch < 8; ch++) {
                char kmin[12], kmax[12];
                snprintf(kmin, sizeof(kmin), "c%d_min", ch);
                snprintf(kmax, sizeof(kmax), "c%d_max", ch);
                uint16_t lo = 0, hi = 0;
                if (nvs_get_u16(h, kmin, &lo) == ESP_OK &&
                    nvs_get_u16(h, kmax, &hi) == ESP_OK &&
                    hi != lo && hi <= 4095 && lo <= 4095) {
                    s_cal_min_cache[ch] = lo;
                    s_cal_max_cache[ch] = hi;
                    s_cal_valid_mask |= (uint8_t)(1u << (unsigned)ch);
                }
            }
            nvs_close(h);
        }
    }
    if (!(s_cal_valid_mask & (uint8_t)(1u << (unsigned)adc_channel))) {
        return false;
    }
    if (out_min) *out_min = s_cal_min_cache[adc_channel];
    if (out_max) *out_max = s_cal_max_cache[adc_channel];
    return true;
}

esp_err_t p4_hw_cal_save_adc(int8_t adc_channel, uint16_t adc_min, uint16_t adc_max)
{
    if (adc_channel < 0 || adc_channel > 7 || adc_min == adc_max || adc_min > 4095 || adc_max > 4095) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t h;
    esp_err_t err = nvs_open(P4_HW_CAL_NVS_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    char kmin[12], kmax[12];
    snprintf(kmin, sizeof(kmin), "c%d_min", (int)adc_channel);
    snprintf(kmax, sizeof(kmax), "c%d_max", (int)adc_channel);
    err = nvs_set_u16(h, kmin, adc_min);
    if (err == ESP_OK) err = nvs_set_u16(h, kmax, adc_max);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    if (err == ESP_OK) {
        s_cal_min_cache[adc_channel] = adc_min;
        s_cal_max_cache[adc_channel] = adc_max;
        s_cal_valid_mask |= (uint8_t)(1u << (unsigned)adc_channel);
        for (size_t i = 0; i < s_count; i++) {
            if (s_slots[i].desc.hw.type == P4_HW_ADC &&
                s_slots[i].desc.hw.adc_channel == adc_channel) {
                s_slots[i].desc.hw.adc_min = adc_min;
                s_slots[i].desc.hw.adc_max = adc_max;
            }
        }
        ESP_LOGI(TAG, "Saved ADC1_CH%d calibration to NVS: [%u, %u]",
                 (int)adc_channel, (unsigned)adc_min, (unsigned)adc_max);
    }
    return err;
}

esp_err_t p4_hw_cal_clear_all(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(P4_HW_CAL_NVS_NS, NVS_READWRITE, &h);
    if (err == ESP_OK) {
        err = nvs_erase_all(h);
        if (err == ESP_OK) err = nvs_commit(h);
        nvs_close(h);
    }
    s_cal_valid_mask = 0;
    for (size_t i = 0; i < s_count; i++) {
        if (s_slots[i].desc.hw.type == P4_HW_ADC) {
            s_slots[i].desc.hw.adc_min = 0;
            s_slots[i].desc.hw.adc_max = 0;
        }
    }
    return err;
}

int p4_hw_adc_read_raw(int8_t adc_channel, uint8_t samples)
{
    adc_lock();
    if (!ensure_adc1_channel_locked(adc_channel)) {
        adc_unlock();
        return -1;
    }
    if (samples == 0) samples = 1;
    int sum = 0;
    int ok = 0;
    for (uint8_t i = 0; i < samples; i++) {
        int raw = 0;
        if (adc_oneshot_read(s_adc1, (adc_channel_t)adc_channel, &raw) == ESP_OK) {
            sum += raw;
            ok++;
        }
    }
    adc_unlock();
    return (ok > 0) ? (sum / ok) : -1;
}

size_t p4_hw_adc_list_channels(int8_t *out_channels, size_t max_channels)
{
    size_t n = 0;
    for (size_t i = 0; i < s_count && n < max_channels; i++) {
        if (s_slots[i].desc.hw.type == P4_HW_ADC && s_slots[i].desc.hw.adc_channel >= 0) {
            int8_t ch = s_slots[i].desc.hw.adc_channel;
            bool dup = false;
            for (size_t j = 0; j < n; j++) {
                if (out_channels[j] == ch) { dup = true; break; }
            }
            if (!dup) out_channels[n++] = ch;
        }
    }
    return n;
}

void p4_ctrl_set_led(uint16_t id, uint8_t level)
{
    int idx = find_slot(id);
    if (idx < 0) return;
    if (s_slots[idx].led_level != level) {
        s_slots[idx].led_level = level;
        s_leds_dirty = true;
    }
    if (s_slots[idx].desc.hw.led_gpio >= 0) {
        gpio_set_level((gpio_num_t)s_slots[idx].desc.hw.led_gpio, level > 0 ? 1 : 0);
    }
}

void p4_controls_handle_midi_cc(uint8_t cc, float norm_val)
{
    if (cc >= 128) return;

    /* Support 14-bit MIDI CC pairs (MSB 0..31 + LSB 32..63) when LSB is unbound */
    if (cc < 32) {
        s_cc_msb_raw[cc] = (int16_t)(norm_val * 127.0f + 0.5f);
    } else if (cc < 64 && s_cc_lut[cc] == -1 && s_cc_msb_raw[cc - 32] >= 0) {
        uint8_t msb_cc = (uint8_t)(cc - 32);
        int16_t lsb = (int16_t)(norm_val * 127.0f + 0.5f);
        int16_t val14 = (int16_t)((s_cc_msb_raw[msb_cc] << 7) | (lsb & 0x7F));
        norm_val = (float)val14 * (1.0f / 16383.0f);
        cc = msb_cc;
    }

    int16_t idx = s_cc_lut[cc];
    if (idx >= 0) {
        p4_ctrl_set_value(s_slots[idx].desc.id, norm_val, P4_CTRL_SRC_USB_MIDI);
        return;
    }
    if (idx == -2) {
        for (size_t i = 0; i < s_count; i++) {
            if (s_slots[i].desc.midi_cc == (int16_t)cc) {
                p4_ctrl_set_value(s_slots[i].desc.id, norm_val, P4_CTRL_SRC_USB_MIDI);
            }
        }
    }
}

/* Core 0 deterministic physical hardware scanner (GPIO buttons, quadrature encoders, custom drivers) */
static void hw_scanner_task(void *arg)
{
    (void)arg;
    static const int8_t quad_lut[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

    while (1) {
        if (s_mcp_count > 0) {
            mcp23017_poll_all();
        }
        for (size_t i = 0; i < s_count; i++) {
            ctrl_slot_t *s = &s_slots[i];
            const p4_hw_binding_t *hw = &s->desc.hw;
            if (hw->type == P4_HW_NONE) continue;

            if (hw->type == P4_HW_MCP23017_BTN && hw->gpio_a >= 0) {
                uint8_t addr = hw->mux_addr ? hw->mux_addr : 0x20;
                uint8_t pressed = (mcp23017_get_bit(addr, hw->gpio_a) == 0) ? 1 : 0;
                if (pressed != s->hw_last_state) {
                    if (++s->hw_debounce >= 2) {
                        s->hw_last_state = pressed;
                        s->hw_debounce = 0;
                        if (s->desc.toggle) {
                            if (pressed) p4_ctrl_set_value(s->desc.id, s->value > 0.5f ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
                        } else {
                            p4_ctrl_set_value(s->desc.id, (float)pressed, P4_CTRL_SRC_HARDWARE);
                        }
                    }
                } else {
                    s->hw_debounce = 0;
                }
            } else if (hw->type == P4_HW_MCP23017_ENC && hw->gpio_a >= 0 && hw->gpio_b >= 0) {
                uint8_t addr = hw->mux_addr ? hw->mux_addr : 0x20;
                uint8_t ab = (uint8_t)((mcp23017_get_bit(addr, hw->gpio_a) << 1) |
                                        mcp23017_get_bit(addr, hw->gpio_b));
                uint8_t trans = ((s->hw_last_state & 0x03) << 2) | ab;
                int8_t delta = quad_lut[trans];
                s->hw_last_state = ab;
                if (delta != 0) {
                    p4_ctrl_set_value(s->desc.id, (float)delta, P4_CTRL_SRC_HARDWARE);
                }
            } else if (hw->type == P4_HW_GPIO_BTN && hw->gpio_a >= 0) {
                uint8_t pressed = (gpio_get_level((gpio_num_t)hw->gpio_a) == 0) ? 1 : 0;
                if (pressed != s->hw_last_state) {
                    if (++s->hw_debounce >= 3) {
                        s->hw_last_state = pressed;
                        s->hw_debounce = 0;
                        if (s->desc.toggle) {
                            if (pressed) {
                                float nv = s->value > 0.5f ? 0.0f : 1.0f;
                                p4_ctrl_set_value(s->desc.id, nv, P4_CTRL_SRC_HARDWARE);
                            }
                        } else {
                            p4_ctrl_set_value(s->desc.id, (float)pressed, P4_CTRL_SRC_HARDWARE);
                        }
                    }
                } else {
                    s->hw_debounce = 0;
                }
            } else if (hw->type == P4_HW_ENCODER_GPIO && hw->gpio_a >= 0 && hw->gpio_b >= 0) {
                uint8_t ab = ((gpio_get_level((gpio_num_t)hw->gpio_a) & 1) << 1) |
                             (gpio_get_level((gpio_num_t)hw->gpio_b) & 1);
                uint8_t trans = ((s->hw_last_state & 0x03) << 2) | ab;
                int8_t delta = quad_lut[trans];
                s->hw_last_state = ab;
                if (delta != 0) {
                    p4_ctrl_set_value(s->desc.id, (float)delta, P4_CTRL_SRC_HARDWARE);
                }
            } else if (hw->type == P4_HW_ADC && s_adc1 && hw->adc_channel >= 0) {
                int raw = 0;
                if (adc1_read_safe(hw->adc_channel, &raw) == ESP_OK) {
                    int lo = (int)hw->adc_min;
                    int hi = (hw->adc_max != 0) ? (int)hw->adc_max : 4095;
                    float norm = (hi != lo) ? (float)(raw - lo) / (float)(hi - lo) : 0.0f;
                    if (norm < 0.0f) norm = 0.0f;
                    if (norm > 1.0f) norm = 1.0f;
                    if (!s->hw_adc_primed) {
                        /* Seed fader baseline on first read so a stationary fader never fights encoders/touch */
                        s->hw_adc_smooth    = norm;
                        s->hw_adc_last_sent = norm;
                        s->hw_adc_primed    = true;
                    } else {
                        s->hw_adc_smooth += 0.25f * (norm - s->hw_adc_smooth);
                        float out = s->hw_adc_smooth;
                        if (norm == 0.0f && out < 0.01f) out = 0.0f;
                        if (norm == 1.0f && out > 0.99f) out = 1.0f;
                        if (fabsf(out - s->hw_adc_last_sent) > 0.012f ||
                            ((out == 0.0f || out == 1.0f) && out != s->hw_adc_last_sent)) {
                            s->hw_adc_last_sent = out;
                            p4_ctrl_set_value(s->desc.id, out, P4_CTRL_SRC_HARDWARE);
                        }
                    }
                }
            } else if (hw->type == P4_HW_FSR_PAD && s_adc1 && hw->adc_channel >= 0) {
                int raw = 0;
                if (adc1_read_safe(hw->adc_channel, &raw) == ESP_OK) {
                    uint16_t thr = hw->threshold ? hw->threshold : 250;
                    if (raw >= (int)thr) {
                        float vel = (float)(raw - thr) / (float)(4095 - thr);
                        if (vel < 0.05f) vel = 0.05f;
                        if (vel > 1.0f) vel = 1.0f;
                        if (!s->hw_pad_active) {
                            s->hw_pad_active = true;
                            p4_ctrl_set_value(s->desc.id, vel, P4_CTRL_SRC_HARDWARE);
                            if (s->desc.midi_note >= 0) {
                                p4_event_t nev = { .type = P4_EVT_NOTE_ON, .channel = 0,
                                                   .id = (uint16_t)s->desc.midi_note, .value = vel };
                                p4_audio_post_event(&nev);
                            }
                        } else if (s->desc.pressure_sensitive && fabsf(vel - s->value) > 0.02f) {
                            p4_ctrl_set_value(s->desc.id, vel, P4_CTRL_SRC_HARDWARE);
                        }
                    } else if (s->hw_pad_active && raw < (int)(thr / 2)) {
                        s->hw_pad_active = false;
                        p4_ctrl_set_value(s->desc.id, 0.0f, P4_CTRL_SRC_HARDWARE);
                        if (s->desc.midi_note >= 0) {
                            p4_event_t nev = { .type = P4_EVT_NOTE_OFF, .channel = 0,
                                               .id = (uint16_t)s->desc.midi_note, .value = 0.0f };
                            p4_audio_post_event(&nev);
                        }
                    }
                }
            } else if (hw->type == P4_HW_CUSTOM && hw->custom_read) {
                float nv = hw->custom_read(s->desc.id, hw->custom_ctx);
                if (fabsf(nv - s->value) > 0.005f) {
                    p4_ctrl_set_value(s->desc.id, nv, P4_CTRL_SRC_HARDWARE);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2)); /* 500 Hz scan rate */
    }
}

esp_err_t p4_controls_start_hw_scanner(void)
{
    if (s_hw_scanner_started) return ESP_OK;
    s_hw_scanner_started = true;
    xTaskCreatePinnedToCore(hw_scanner_task, "p4_hw_io", 6144, NULL, 7, NULL, 0);
    return ESP_OK;
}

size_t p4_controls_serialize_schema(char *out_buf, size_t out_size)
{
    if (!out_buf || out_size < 64) return 0;
    size_t pos = (size_t)snprintf(out_buf, out_size,
                                  "{\"type\":\"schema\",\"name\":\"%s\",\"mode\":\"%s\",\"controls\":[",
                                  s_synth_name, s_layout_mode);

    for (size_t i = 0; i < s_count; i++) {
        const ctrl_slot_t *s = &s_slots[i];
        int n = snprintf(out_buf + pos, out_size - pos,
                         "%s{\"id\":%u,\"t\":\"%s\",\"w\":\"%s\",\"g\":\"%s\",\"l\":\"%s\",\"v\":%.2f",
                         (i > 0) ? "," : "",
                         (unsigned)s->desc.id,
                         type_to_str(s->desc.type),
                         widget_to_str(&s->desc),
                         s->desc.group ? s->desc.group : "Main",
                         s->desc.label ? s->desc.label : "",
                         s->value);
        if (n < 0 || pos + (size_t)n + 32 >= out_size) break;
        pos += (size_t)n;
        if (s->desc.midi_cc >= 0)   pos += (size_t)snprintf(out_buf + pos, out_size - pos, ",\"cc\":%d", (int)s->desc.midi_cc);
        if (s->desc.midi_note >= 0) pos += (size_t)snprintf(out_buf + pos, out_size - pos, ",\"note\":%d", (int)s->desc.midi_note);
        if (s->desc.toggle)         pos += (size_t)snprintf(out_buf + pos, out_size - pos, ",\"tg\":1");
        if (s->desc.hw.type != P4_HW_NONE) pos += (size_t)snprintf(out_buf + pos, out_size - pos, ",\"hw\":1");
        out_buf[pos++] = '}';
    }

    pos += (size_t)snprintf(out_buf + pos, out_size - pos, "]}");
    return pos;
}

size_t p4_controls_get_leds(uint8_t *out_buf, size_t max_len)
{
    size_t n = s_count < max_len ? s_count : max_len;
    for (size_t i = 0; i < n; i++) {
        out_buf[i] = s_slots[i].led_level;
    }
    return n;
}

bool p4_controls_leds_dirty(void)
{
    return s_leds_dirty;
}

size_t p4_controls_serialize_leds(char *out_buf, size_t out_size)
{
    if (!out_buf || out_size < 32) return 0;
    s_leds_dirty = false;
    size_t pos = (size_t)snprintf(out_buf, out_size, "{\"type\":\"leds\",\"m\":[");
    bool first = true;
    for (size_t i = 0; i < s_count; i++) {
        if (s_slots[i].desc.type == P4_CTRL_BUTTON || s_slots[i].desc.type == P4_CTRL_LED || s_slots[i].desc.type == P4_CTRL_PAD) {
            int n = snprintf(out_buf + pos, out_size - pos, "%s[%u,%u]",
                             first ? "" : ",", (unsigned)s_slots[i].desc.id, (unsigned)s_slots[i].led_level);
            if (n < 0 || pos + (size_t)n + 4 >= out_size) break;
            pos += (size_t)n;
            first = false;
        }
    }
    pos += (size_t)snprintf(out_buf + pos, out_size - pos, "]}");
    return pos;
}
