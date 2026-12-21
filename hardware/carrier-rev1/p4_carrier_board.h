#pragma once

/*
 * P4-1 Synth Open-Source Reference Carrier Board (Rev 1.0)
 * Target: Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2)
 *
 * ZERO pin conflicts with onboard Waveshare Rev 1.2 peripherals:
 *   - ES8311 Audio Codec + NS4150B PA: GPIO 7, 8, 9, 10, 11, 12, 13, 53
 *   - ESP32-C6 4-Bit SDIO + Reset:     GPIO 14, 15, 16, 17, 18, 19, 54
 *   - microSD 4-Bit SDMMC Slot 0:      GPIO 39, 40, 41, 42, 43, 44
 *   - USB Console UART0:               GPIO 37, 38
 */

#include "driver/spi_master.h"
#include "driver/uart.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display_sinks.h"
#include "p4synth/p4_uart_midi.h"

/* ---- 3.5mm TRS Type-A Hardware MIDI IN/OUT (UART1 @ 31,250 baud) ---- */
#define P4_CARRIER_MIDI_UART     UART_NUM_1
#define P4_CARRIER_MIDI_TX_GPIO  20
#define P4_CARRIER_MIDI_RX_GPIO  21

/* ---- Optional SPI ST7789 240x240 IPS LCD (SPI2_HOST @ 40 MHz) ---- */
#define P4_CARRIER_LCD_SPI_HOST  SPI2_HOST
#define P4_CARRIER_LCD_SCLK_GPIO 22
#define P4_CARRIER_LCD_MOSI_GPIO 23
#define P4_CARRIER_LCD_CS_GPIO   24
#define P4_CARRIER_LCD_DC_GPIO   25
#define P4_CARRIER_LCD_RST_GPIO  26
#define P4_CARRIER_LCD_BL_GPIO   27

/* ---- 2 x Quadrature Rotary Encoders with Push Switches ---- */
#define P4_CARRIER_ENC0_A_GPIO    2
#define P4_CARRIER_ENC0_B_GPIO    3
#define P4_CARRIER_ENC0_SW_GPIO   4
#define P4_CARRIER_ENC1_A_GPIO    5
#define P4_CARRIER_ENC1_B_GPIO    6
#define P4_CARRIER_ENC1_SW_GPIO  28

/* ---- 4 x Tactile Illuminated Buttons (Active-Low with Internal Pull-Up) ---- */
#define P4_CARRIER_BTN0_GPIO     29
#define P4_CARRIER_BTN1_GPIO     30
#define P4_CARRIER_BTN2_GPIO     31
#define P4_CARRIER_BTN3_GPIO     32

/* ---- 4 x Analog Potentiometers / Faders (ESP32-P4 ADC1 Channels 0..3) ---- */
#define P4_CARRIER_POT0_ADC_CH    0
#define P4_CARRIER_POT1_ADC_CH    1
#define P4_CARRIER_POT2_ADC_CH    2
#define P4_CARRIER_POT3_ADC_CH    3

#define P4_CARRIER_ST7789_CONFIG() { \
    .spi_host      = P4_CARRIER_LCD_SPI_HOST, \
    .gpio_sclk     = P4_CARRIER_LCD_SCLK_GPIO, \
    .gpio_mosi     = P4_CARRIER_LCD_MOSI_GPIO, \
    .gpio_cs       = P4_CARRIER_LCD_CS_GPIO, \
    .gpio_dc       = P4_CARRIER_LCD_DC_GPIO, \
    .gpio_rst      = P4_CARRIER_LCD_RST_GPIO, \
    .gpio_bl       = P4_CARRIER_LCD_BL_GPIO, \
    .pclk_hz       = 40 * 1000 * 1000, \
    .width         = 240, \
    .height        = 240, \
    .invert_colors = true, \
    .swap_xy       = false, \
    .mirror_x      = false, \
    .mirror_y      = false, \
}

#define P4_CARRIER_UART_MIDI_CONFIG(cb_fn, ctx_ptr) { \
    .uart_num         = P4_CARRIER_MIDI_UART, \
    .tx_gpio          = P4_CARRIER_MIDI_TX_GPIO, \
    .rx_gpio          = P4_CARRIER_MIDI_RX_GPIO, \
    .forward_to_audio = true, \
    .cb               = (cb_fn), \
    .user_ctx         = (ctx_ptr), \
}
