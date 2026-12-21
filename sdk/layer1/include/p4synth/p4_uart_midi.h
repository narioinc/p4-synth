#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef void (*p4_uart_midi_cb_t)(const p4_event_t *evt, void *user_ctx);

typedef struct {
    int uart_num;           /*!< ESP32-P4 UART port (e.g. UART_NUM_1 or UART_NUM_2) */
    int tx_gpio;            /*!< TRS MIDI OUT GPIO (-1 if RX-only) */
    int rx_gpio;            /*!< TRS MIDI IN GPIO (-1 if TX-only) */
    bool forward_to_audio;  /*!< Auto-post decoded MIDI events to Core 1 p4_audio_post_event() */
    p4_uart_midi_cb_t cb;   /*!< Optional Core 0 event listener */
    void *user_ctx;
} p4_uart_midi_config_t;

/**
 * @brief Start hardware 31,250-baud 8N1 TRS/DIN MIDI IN & OUT on ESP32-P4.
 */
esp_err_t p4_uart_midi_start(const p4_uart_midi_config_t *cfg);

/**
 * @brief Send raw MIDI 1.0 bytes over TRS/DIN MIDI OUT.
 */
esp_err_t p4_uart_midi_send_bytes(const uint8_t *data, size_t len);
esp_err_t p4_uart_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel);
esp_err_t p4_uart_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel);
esp_err_t p4_uart_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t val);
esp_err_t p4_uart_midi_send_clock(void);

#ifdef __cplusplus
}
#endif
