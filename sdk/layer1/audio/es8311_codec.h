#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Return (and lazily initialize) the shared board I2C0 master bus (GPIO 7 SDA, GPIO 8 SCL).
 *        Shared safely by ES8311 (0x18), Waveshare 7-DSI-TOUCH-A MCU (0x45), and GT9271/GT911 (0x5D/0x14).
 */
i2c_master_bus_handle_t p4_board_get_i2c_bus(void);

typedef struct {
    int i2c_sda_gpio;
    int i2c_scl_gpio;
    int pa_ctrl_gpio;
    uint8_t i2c_addr;
    uint32_t sample_rate;
    uint8_t volume_pct;
    bool enable_speaker_pa;
    bool enable_adc;
    uint8_t mic_gain_db; /* 0..42 dB in 6 dB steps (default 18 dB when enable_adc=true) */
} p4_es8311_config_t;

esp_err_t p4_es8311_init(const p4_es8311_config_t *cfg);
esp_err_t p4_es8311_set_volume(uint8_t volume_pct);
esp_err_t p4_es8311_set_adc_gain(uint8_t mic_gain_db, uint8_t digital_vol_pct);
esp_err_t p4_es8311_set_mute(bool mute);
esp_err_t p4_es8311_set_speaker_pa(bool enable);

#ifdef __cplusplus
}
#endif
