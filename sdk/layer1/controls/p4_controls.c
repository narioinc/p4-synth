#include "p4synth/p4_controls.h"
#include "p4synth/p4_audio.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_log.h"

static const char *TAG = "p4_controls";

typedef struct {
    p4_ctrl_desc_t desc;
    float value;
    uint8_t led_level;
    /* Hardware debounce / quadrature state */
    uint8_t hw_last_state;
    uint8_t hw_debounce;
} ctrl_slot_t;

static ctrl_slot_t s_slots[P4_MAX_CONTROLS];
static size_t s_count = 0;
static char s_synth_name[48] = "P4-1 Synth";
static char s_layout_mode[24] = "layer1_dynamic";
static p4_ctrl_change_cb_t s_cb = NULL;
static void *s_cb_ctx = NULL;
static bool s_hw_scanner_started = false;
static volatile bool s_leds_dirty = false;

static int find_slot(uint16_t id)
{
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
    if (synth_name) snprintf(s_synth_name, sizeof(s_synth_name), "%.47s", synth_name);
    if (layout_mode) snprintf(s_layout_mode, sizeof(s_layout_mode), "%.23s", layout_mode);
    ESP_LOGI(TAG, "Control Surface initialized (synth='%s', mode='%s')", s_synth_name, s_layout_mode);
    return ESP_OK;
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
    ctrl_slot_t *slot = &s_slots[s_count++];
    memset(slot, 0, sizeof(*slot));
    slot->desc = *desc;
    slot->value = desc->def;
    init_hw_pin(&desc->hw);
    return ESP_OK;
}

void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx)
{
    s_cb = cb;
    s_cb_ctx = user_ctx;
}

void p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src)
{
    int idx = find_slot(id);
    if (idx < 0) return;

    ctrl_slot_t *slot = &s_slots[idx];
    if (slot->desc.type != P4_CTRL_ENCODER) {
        if (value < 0.0f) value = 0.0f;
        if (value > 1.0f) value = 1.0f;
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
}

float p4_ctrl_get_value(uint16_t id)
{
    int idx = find_slot(id);
    return (idx >= 0) ? s_slots[idx].value : 0.0f;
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
    for (size_t i = 0; i < s_count; i++) {
        if (s_slots[i].desc.midi_cc == (int16_t)cc) {
            p4_ctrl_set_value(s_slots[i].desc.id, norm_val, P4_CTRL_SRC_USB_MIDI);
        }
    }
}

/* Core 0 deterministic physical hardware scanner (GPIO buttons, quadrature encoders, custom drivers) */
static void hw_scanner_task(void *arg)
{
    (void)arg;
    static const int8_t quad_lut[16] = {0, -1, 1, 0, 1, 0, 0, -1, -1, 0, 0, 1, 0, 1, -1, 0};

    while (1) {
        for (size_t i = 0; i < s_count; i++) {
            ctrl_slot_t *s = &s_slots[i];
            const p4_hw_binding_t *hw = &s->desc.hw;
            if (hw->type == P4_HW_NONE) continue;

            if (hw->type == P4_HW_GPIO_BTN && hw->gpio_a >= 0) {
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
    xTaskCreatePinnedToCore(hw_scanner_task, "p4_hw_io", 3072, NULL, 7, NULL, 0);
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
