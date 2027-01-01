#pragma once

/**
 * @file p4_board_waveshare_p4_devkit.h
 * @brief Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2 (ESP32-P4 + ESP32-C6-MINI) Pinout & I2C Presets.
 *
 * Exact pinout for the P4-One reference board (audio, 7" DSI LCD, SDMMC, C6 SDIO, and 40-pin header).
 */

/* Shared I2C0 Bus (ES8311, 7" DSI MCU, GT9271 Touch, MCP23017s) */
#define WS_P4_DEVKIT_I2C_SDA_GPIO    7
#define WS_P4_DEVKIT_I2C_SCL_GPIO    8
#define WS_P4_DEVKIT_I2C_CLK_HZ      400000

/* I2C Peripheral Addresses */
#define WS_P4_DEVKIT_ADDR_ES8311     0x18  /* Onboard ES8311 Audio Codec */
#define WS_P4_DEVKIT_ADDR_DSI_MCU    0x45  /* Waveshare 7-DSI-TOUCH-A Companion MCU (BL + Reset) */
#define WS_P4_DEVKIT_ADDR_GT9271     0x5D  /* Waveshare 7-DSI-TOUCH-A Touch (fallback 0x14) */
#define WS_P4_DEVKIT_ADDR_MCP1       0x20  /* P4-One MCP23017 #1 (DFR0626 all-OFF = 0x27) */
#define WS_P4_DEVKIT_ADDR_MCP2       0x21  /* P4-One MCP23017 #2 (DFR0626 A0-ON   = 0x26) */

/* Onboard Audio I2S0 (ES8311 + NS4150B Speaker PA) */
#define WS_P4_DEVKIT_I2S_MCLK_GPIO   13
#define WS_P4_DEVKIT_I2S_BCLK_GPIO   12
#define WS_P4_DEVKIT_I2S_WS_GPIO     10
#define WS_P4_DEVKIT_I2S_DOUT_GPIO   9
#define WS_P4_DEVKIT_I2S_DIN_GPIO    11
#define WS_P4_DEVKIT_PA_CTRL_GPIO    53

/* Onboard ESP32-C6-MINI 4-Bit SDIO Link */
#define WS_P4_DEVKIT_C6_CLK_GPIO     18
#define WS_P4_DEVKIT_C6_CMD_GPIO     19
#define WS_P4_DEVKIT_C6_D0_GPIO      14
#define WS_P4_DEVKIT_C6_D1_GPIO      15
#define WS_P4_DEVKIT_C6_D2_GPIO      16
#define WS_P4_DEVKIT_C6_D3_GPIO      17
#define WS_P4_DEVKIT_C6_RST_GPIO     54

/* Onboard microSD 4-Bit SDMMC Slot 0 */
#define WS_P4_DEVKIT_SD_CLK_GPIO     43
#define WS_P4_DEVKIT_SD_CMD_GPIO     44
#define WS_P4_DEVKIT_SD_D0_GPIO      39
#define WS_P4_DEVKIT_SD_D1_GPIO      40
#define WS_P4_DEVKIT_SD_D2_GPIO      41
#define WS_P4_DEVKIT_SD_D3_GPIO      42

/* P4-One Control Surface 40-Pin Header Assignments */
#define WS_P4_DEVKIT_INT_MCP1_GPIO   2
#define WS_P4_DEVKIT_INT_MCP2_GPIO   3
#define WS_P4_DEVKIT_FADER1_GPIO     21    /* ADC1_CH5 */
#define WS_P4_DEVKIT_FADER2_GPIO     22    /* ADC1_CH6 */
#define WS_P4_DEVKIT_HTTM_PLAY_GPIO  4
#define WS_P4_DEVKIT_HTTM_PAUSE_GPIO 5
#define WS_P4_DEVKIT_HTTM_REC_GPIO   6
#define WS_P4_DEVKIT_HTTM_MUTE_GPIO  20
#define WS_P4_DEVKIT_HTTM_SHIFT_GPIO 23
