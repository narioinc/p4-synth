#pragma once

/**
 * @file p4_board_waveshare_p4_lcd.h
 * @brief Waveshare ESP32-P4-WIFI6-Touch-LCD-X Family Pinout & I2C Peripheral Address Presets.
 *
 * Covers the Waveshare ESP32-P4-WIFI6-Touch-LCD-4B / 4.3 / 5 / 7 / 10.1 series.
 */

/* Shared I2C0 Bus */
#define WS_P4_LCD_I2C_SDA_GPIO   7
#define WS_P4_LCD_I2C_SCL_GPIO   8
#define WS_P4_LCD_I2C_CLK_HZ     400000

/* I2C Peripheral Addresses */
#define WS_P4_LCD_ADDR_ES8311    0x18  /* Low-power Mono/Stereo Audio Codec */
#define WS_P4_LCD_ADDR_ES7210    0x40  /* Dual-Mic Audio ADC / AEC */
#define WS_P4_LCD_ADDR_GT9XX_A   0x5D  /* Goodix GT911 / GT9271 Touch (Primary) */
#define WS_P4_LCD_ADDR_GT9XX_B   0x14  /* Goodix GT911 / GT9271 Touch (Alt) */

/* Audio I2S0 + Speaker PA */
#define WS_P4_LCD_I2S_MCLK_GPIO  13
#define WS_P4_LCD_I2S_BCLK_GPIO  12
#define WS_P4_LCD_I2S_WS_GPIO    10
#define WS_P4_LCD_I2S_DOUT_GPIO  9
#define WS_P4_LCD_I2S_DIN_GPIO   11
#define WS_P4_LCD_PA_CTRL_GPIO   53
