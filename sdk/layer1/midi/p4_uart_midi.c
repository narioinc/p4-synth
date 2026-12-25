#include "p4synth/p4_uart_midi.h"
#include "p4synth/p4_audio.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/uart.h"
#include "esp_log.h"

static const char *TAG = "p4_uart_midi";

static p4_uart_midi_config_t s_cfg;
static bool s_started = false;

static void dispatch_ev(const p4_event_t *ev)
{
    if (s_cfg.forward_to_audio) p4_audio_post_event(ev);
    if (s_cfg.cb) s_cfg.cb(ev, s_cfg.user_ctx);
}

static void uart_midi_rx_task(void *arg)
{
    (void)arg;
    uint8_t rxbuf[64];
    uint8_t run_status = 0;
    uint8_t d1 = 0;
    uint8_t state = 0; /* 0 = wait d1, 1 = wait d2 */

    while (1) {
        int n = uart_read_bytes((uart_port_t)s_cfg.uart_num, rxbuf, sizeof(rxbuf), pdMS_TO_TICKS(20));
        for (int i = 0; i < n; i++) {
            uint8_t b = rxbuf[i];
            /* System Realtime (single byte, does not disturb running status) */
            if (b >= 0xF8) {
                p4_event_t ev = {0};
                if (b == 0xF8) ev.type = P4_EVT_CLOCK;
                else if (b == 0xFA) ev.type = P4_EVT_START;
                else if (b == 0xFB) ev.type = P4_EVT_CONTINUE;
                else if (b == 0xFC) ev.type = P4_EVT_STOP;
                if (ev.type != P4_EVT_NONE) dispatch_ev(&ev);
                continue;
            }
            if (b & 0x80) {
                if (b >= 0xF0) {
                    run_status = 0; /* System common / SysEx resets running status */
                } else {
                    run_status = b;
                }
                state = 0;
                continue;
            }
            if (run_status == 0) continue;

            uint8_t cmd = run_status & 0xF0;
            uint8_t ch = run_status & 0x0F;
            /* 1-data-byte channel messages: Program Change (0xC0), Channel Pressure (0xD0) */
            if (cmd == 0xC0 || cmd == 0xD0) {
                p4_event_t ev = {
                    .type = (cmd == 0xC0) ? P4_EVT_PROGRAM_CHANGE : P4_EVT_CHANNEL_PRESSURE,
                    .channel = ch,
                    .id = (cmd == 0xC0) ? b : 0,
                    .value = (cmd == 0xC0) ? 1.0f : ((float)b / 127.0f),
                };
                dispatch_ev(&ev);
                continue;
            }
            /* 2-data-byte channel messages */
            if (state == 0) {
                d1 = b;
                state = 1;
            } else {
                uint8_t d2 = b;
                state = 0;
                p4_event_t ev = { .channel = ch };
                if (cmd == 0x90) {
                    ev.id = d1;
                    ev.type = (d2 == 0) ? P4_EVT_NOTE_OFF : P4_EVT_NOTE_ON;
                    ev.value = (float)d2 / 127.0f;
                } else if (cmd == 0x80) {
                    ev.id = d1; ev.type = P4_EVT_NOTE_OFF; ev.value = (float)d2 / 127.0f;
                } else if (cmd == 0xB0) {
                    ev.id = d1; ev.type = P4_EVT_CC; ev.value = (float)d2 / 127.0f;
                } else if (cmd == 0xA0) {
                    ev.id = d1; ev.type = P4_EVT_POLY_AFTERTOUCH; ev.value = (float)d2 / 127.0f;
                } else if (cmd == 0xE0) {
                    int v14 = ((int)d2 << 7) | (int)d1;
                    ev.type = P4_EVT_PITCH_BEND;
                    ev.value = (float)(v14 - 8192) / 8192.0f;
                }
                if (ev.type != P4_EVT_NONE) dispatch_ev(&ev);
            }
        }
    }
}

esp_err_t p4_uart_midi_start(const p4_uart_midi_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;
    s_cfg = *cfg;

    uart_config_t ucfg = {
        .baud_rate = 31250,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install((uart_port_t)cfg->uart_num, 512, 256, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config((uart_port_t)cfg->uart_num, &ucfg));
    ESP_ERROR_CHECK(uart_set_pin((uart_port_t)cfg->uart_num,
                                 cfg->tx_gpio >= 0 ? cfg->tx_gpio : UART_PIN_NO_CHANGE,
                                 cfg->rx_gpio >= 0 ? cfg->rx_gpio : UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    s_started = true;
    if (cfg->rx_gpio >= 0) {
        xTaskCreatePinnedToCore(uart_midi_rx_task, "p4_uart_midi", 6144, NULL, 8, NULL, 0);
    }
    ESP_LOGI(TAG, "TRS/DIN UART MIDI started on UART%d (31250 baud, TX=%d, RX=%d)",
             cfg->uart_num, cfg->tx_gpio, cfg->rx_gpio);
    return ESP_OK;
}

esp_err_t p4_uart_midi_send_bytes(const uint8_t *data, size_t len)
{
    if (!s_started || !data || len == 0 || s_cfg.tx_gpio < 0) return ESP_ERR_INVALID_STATE;
    int w = uart_write_bytes((uart_port_t)s_cfg.uart_num, data, len);
    return (w == (int)len) ? ESP_OK : ESP_FAIL;
}

esp_err_t p4_uart_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t b[3] = { (uint8_t)(0x90 | (ch & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)(vel & 0x7F) };
    return p4_uart_midi_send_bytes(b, 3);
}

esp_err_t p4_uart_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel)
{
    uint8_t b[3] = { (uint8_t)(0x80 | (ch & 0x0F)), (uint8_t)(note & 0x7F), (uint8_t)(vel & 0x7F) };
    return p4_uart_midi_send_bytes(b, 3);
}

esp_err_t p4_uart_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t val)
{
    uint8_t b[3] = { (uint8_t)(0xB0 | (ch & 0x0F)), (uint8_t)(cc & 0x7F), (uint8_t)(val & 0x7F) };
    return p4_uart_midi_send_bytes(b, 3);
}

esp_err_t p4_uart_midi_send_clock(void)
{
    uint8_t b = 0xF8;
    return p4_uart_midi_send_bytes(&b, 1);
}
