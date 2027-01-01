#pragma once

/**
 * @file p4_board_tab5.h
 * @brief M5Stack Tab5 (ESP32-P4 + ESP32-C6) Pinout & I2C Peripheral Address Presets.
 *
 * Header-only convenience map for developers porting P4-Synth / Layer 1 apps to M5Stack Tab5.
 */

/* Internal I2C0 Bus */
#define TAB5_I2C_SDA_GPIO        31
#define TAB5_I2C_SCL_GPIO        32
#define TAB5_I2C_CLK_HZ          400000

/* I2C Peripheral Addresses */
#define TAB5_I2C_ADDR_ES8388     0x10  /* 24-bit Stereo Audio Codec */
#define TAB5_I2C_ADDR_RX8130     0x32  /* Real-Time Clock */
#define TAB5_I2C_ADDR_ES7210     0x40  /* 4-ch Mic ADC / AEC */
#define TAB5_I2C_ADDR_INA226     0x41  /* Battery Voltage / Current Monitor (5 mOhm shunt) */
#define TAB5_I2C_ADDR_PI4IOE0    0x43  /* GPIO Expander 0 (Power / LCD / Speaker PA) */
#define TAB5_I2C_ADDR_PI4IOE1    0x44  /* GPIO Expander 1 (Wi-Fi / USB / Charge) */
#define TAB5_I2C_ADDR_GT911      0x14  /* 5" MIPI-DSI Touch (fallback 0x5D) */
#define TAB5_I2C_ADDR_BMI270     0x68  /* 6-Axis IMU */

/* Audio I2S0 Pins (ES8388 + ES7210) */
#define TAB5_I2S_MCLK_GPIO       30
#define TAB5_I2S_BCLK_GPIO       27
#define TAB5_I2S_WS_GPIO         29
#define TAB5_I2S_DOUT_GPIO       26
#define TAB5_I2S_DIN_GPIO        28

/* Display & Backlight */
#define TAB5_LCD_WIDTH           1280
#define TAB5_LCD_HEIGHT          720
#define TAB5_LCD_BL_GPIO         22
