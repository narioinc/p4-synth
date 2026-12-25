#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "sdkconfig.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4synth.h
 * @brief Top-level P4-1 Synth Layer 1 SDK bootstrap, board pinout, and display mode policy.
 *
 * Call p4synth_init() once at the start of app_main() before bringing up audio,
 * display, touch, or MIDI subsystems. Initializes the IRAM fast-math LUT,
 * shared board buses, and global display output policy.
 */

/**
 * @brief Mutually exclusive display output mode (Physical OR Virtual — never both).
 */
typedef enum {
    P4_DISPLAY_MODE_AUTO     = 0, /*!< Probe attached Waveshare 7" DSI; fallback to WebUI Virtual Display */
    P4_DISPLAY_MODE_PHYSICAL = 1, /*!< Physical display only (WebSocket Virtual Display disabled) */
    P4_DISPLAY_MODE_VIRTUAL  = 2, /*!< WebUI Virtual Display only (physical display disabled) */
} p4_display_mode_t;

#if defined(CONFIG_P4_DISPLAY_MODE_PHYSICAL)
#define P4_DISPLAY_MODE_KCONFIG_DEFAULT P4_DISPLAY_MODE_PHYSICAL
#elif defined(CONFIG_P4_DISPLAY_MODE_VIRTUAL)
#define P4_DISPLAY_MODE_KCONFIG_DEFAULT P4_DISPLAY_MODE_VIRTUAL
#else
#define P4_DISPLAY_MODE_KCONFIG_DEFAULT P4_DISPLAY_MODE_AUTO
#endif

#define P4SYNTH_VERSION_MAJOR 0
#define P4SYNTH_VERSION_MINOR 1
#define P4SYNTH_VERSION_PATCH 0

/**
 * @brief Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) default audio codec pinout (ES8311)
 */
#define P4SYNTH_BOARD_I2S_MCLK_GPIO  13
#define P4SYNTH_BOARD_I2S_SCLK_GPIO  12
#define P4SYNTH_BOARD_I2S_LRCK_GPIO  10
#define P4SYNTH_BOARD_I2S_DOUT_GPIO   9
#define P4SYNTH_BOARD_I2S_DIN_GPIO   11
#define P4SYNTH_BOARD_I2C_SDA_GPIO    7
#define P4SYNTH_BOARD_I2C_SCL_GPIO    8
#define P4SYNTH_BOARD_PA_CTRL_GPIO   53
#define P4SYNTH_BOARD_ES8311_ADDR    0x18

typedef struct {
    uint32_t sample_rate;           /*!< 48000 (native Layer 1) or 44100 (Layer 2 FM-1 parity) */
    uint16_t block_frames;          /*!< 32, 64, or 128 stereo frames per DMA block */
    bool enable_speaker_pa;         /*!< false = 3.5mm headphone jack only; true = also enable speaker amp */
    p4_display_mode_t display_mode; /*!< AUTO, PHYSICAL-only, or VIRTUAL-only (never both!) */
} p4synth_config_t;

#define P4SYNTH_CONFIG_DEFAULT() {                   \
    .sample_rate = 48000,                            \
    .block_frames = 64,                              \
    .enable_speaker_pa = false,                      \
    .display_mode = P4_DISPLAY_MODE_KCONFIG_DEFAULT, \
}

/**
 * @brief Initialize the P4-1 Synth Layer 1 SDK runtime.
 */
esp_err_t p4synth_init(const p4synth_config_t *config);

/**
 * @brief Return a human-readable SDK version string.
 */
const char *p4synth_version_string(void);

#ifdef __cplusplus
}
#endif
