---
sidebar_position: 6
title: Wiring Physical Hardware Controls
---

# Wiring Physical Hardware Controls (`p4_hw_binding_t`)

Every control registered in `p4_controls` works **simultaneously** on the browser Web UI and on physical hardware wired to the Waveshare ESP32-P4 GPIO expansion header. Controls with a physical binding are automatically badged `•HW` in the Web UI and mirror physical movements live to the browser.

## Supported Hardware Binding Types (`p4_hw_type_t`)

| Enum | Hardware Component | Required Fields in `p4_hw_binding_t` |
| :--- | :--- | :--- |
| `P4_HW_NONE` | Virtual / USB-MIDI only | *(none)* |
| `P4_HW_GPIO_BTN` | Tactile push button (active-low with internal pull-up) | `gpio_a`, optional `led_gpio` |
| `P4_HW_ADC` | Direct potentiometer or linear fader | `adc_channel` |
| `P4_HW_ADC_MUX` | Multiplexed pot/fader (e.g., CD74HC4067) | `adc_channel`, `mux_addr` (`0..15`) |
| `P4_HW_ENCODER_GPIO` | Quadrature rotary encoder (EC11) + optional push switch | `gpio_a`, `gpio_b`, optional `gpio_push` |
| `P4_HW_FSR_PAD` | Pressure-sensitive FSR or piezo drum pad | `adc_channel`, `threshold` |
| `P4_HW_CUSTOM` | Any I2C/SPI expander (MCP23017, ADS1115, shift register) | `custom_read`, `custom_ctx` |

## Example: Binding a Physical Button + LED + Rotary Encoder in C

```c
#include "p4synth/p4_controls.h"

void register_custom_hardware_panel(void)
{
    /* Physical PLAY button on GPIO20 with status LED on GPIO21 */
    p4_ctrl_desc_t play_btn = {
        .id = 300,
        .type = P4_CTRL_BUTTON,
        .widget = P4_WIDGET_BUTTON,
        .group = "Transport",
        .label = "PLAY",
        .midi_cc = -1,
        .midi_note = -1,
        .hw = {
            .type = P4_HW_GPIO_BTN,
            .gpio_a = 20,
            .led_gpio = 21,
            .gpio_b = -1,
            .gpio_push = -1,
            .adc_channel = -1,
        },
    };
    p4_ctrl_register(&play_btn);

    /* Physical EC11 quadrature encoder on GPIO22/GPIO23 */
    p4_ctrl_desc_t menu_enc = {
        .id = 320,
        .type = P4_CTRL_ENCODER,
        .widget = P4_WIDGET_ENCODER,
        .group = "Track",
        .label = "TRACK",
        .midi_cc = -1,
        .midi_note = -1,
        .hw = {
            .type = P4_HW_ENCODER_GPIO,
            .gpio_a = 22,
            .gpio_b = 23,
            .gpio_push = 24,
            .led_gpio = -1,
            .adc_channel = -1,
        },
    };
    p4_ctrl_register(&menu_enc);
}
```

## Bidirectional Mirroring (Hardware ↔ Web UI)

Inside your `p4_ctrl_change_cb_t`, mirror physical hardware and USB-MIDI CC changes back to the browser Web UI:

```c
static void on_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    apply_to_my_synth(id, value);
    if (src != P4_CTRL_SRC_WEBUI) {
        p4_sdio_link_send_ctrl(id, value);
    }
}
```
