#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_display_sinks.h
 * @brief Physical Display Drivers & Sink Adapters (Waveshare 7" MIPI-DSI, ST7789 SPI, generic esp_lcd).
 *
 * Probes and attaches physical display panels onto the Layer 1 p4_display runtime,
 * automatically disabling WebSocket Virtual Display streaming when physical is active.
 */

/**
 * @brief Pin & bus configuration for a physical SPI ST7789 240x240 RGB565 LCD.
 */
typedef struct {
    int spi_host;           /*!< SPI host (e.g. SPI2_HOST) */
    int gpio_sclk;
    int gpio_mosi;
    int gpio_cs;
    int gpio_dc;
    int gpio_rst;           /*!< -1 if unused */
    int gpio_bl;            /*!< Backlight GPIO (-1 if always on) */
    uint32_t pclk_hz;       /*!< SPI clock in Hz (default 40 MHz) */
    uint16_t width;         /*!< Default 240 */
    uint16_t height;        /*!< Default 240 */
    bool invert_colors;     /*!< Typically true for IPS ST7789 panels */
    bool swap_xy;
    bool mirror_x;
    bool mirror_y;
} p4_st7789_config_t;

/**
 * @brief Probe I2C0 (GPIO 7/8) for an attached Waveshare 7-DSI-TOUCH-A (Type A) screen
 *        (checks onboard power/backlight MCU at 0x45 and Goodix GT9271/GT911 at 0x5D/0x14).
 */
bool p4_display_probe_waveshare_7dsi(void);

/**
 * @brief Initialize and attach the Waveshare 7-inch DSI LCD Type A (7-DSI-TOUCH-A,
 *        ILI9881C 720x1280 2-lane MIPI-DSI + 0x45 I2C backlight + GT9271/GT911 multi-touch).
 *        Automatically switches Layer 1 to physical-only display mode (stops WebSocket
 *        Virtual Display streaming while keeping all WebUI controls & OTA active!).
 */
esp_err_t p4_display_attach_waveshare_7dsi(void);

/**
 * @brief Set Waveshare 7-DSI-TOUCH-A backlight brightness (0..100%).
 */
esp_err_t p4_display_set_backlight(uint8_t pct);

/**
 * @brief Cleanly blank backlight and assert ILI9881C panel reset LOW before software reboot
 *        or OTA slot switch (prevents the blue no-signal screen & soft-reboot MIPI-DSI lockup).
 */
void p4_display_prepare_reboot(void);

/**
 * @brief Initialize an SPI ST7789 display and register it as a physical Layer 1 display sink.
 *        Disables WebSocket Virtual Display streaming (mutually exclusive).
 */
esp_err_t p4_display_attach_st7789(const p4_st7789_config_t *cfg);

/**
 * @brief Wrap any initialized esp_lcd_panel_handle_t (including Waveshare 4"/5"/7"
 *        MIPI-DSI IPS displays or custom RGB/SPI panels) as a Layer 1 display sink.
 *
 *        If the physical panel is larger than the 240x240 synth framebuffer,
 *        offset_x / offset_y centers or positions the synth viewport on screen.
 */
esp_err_t p4_display_attach_esp_lcd_panel(const char *name,
                                          esp_lcd_panel_handle_t panel,
                                          uint16_t panel_w,
                                          uint16_t panel_h,
                                          int offset_x,
                                          int offset_y);

#ifdef __cplusplus
}
#endif
