#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int i2c_sda_gpio;
    int i2c_scl_gpio;
    int pa_ctrl_gpio;
    uint8_t i2c_addr;
    uint32_t sample_rate;
    uint8_t volume_pct;
    bool enable_speaker_pa;
} p4_es8311_config_t;

esp_err_t p4_es8311_init(const p4_es8311_config_t *cfg);
esp_err_t p4_es8311_set_volume(uint8_t volume_pct);
esp_err_t p4_es8311_set_mute(bool mute);
esp_err_t p4_es8311_set_speaker_pa(bool enable);

#ifdef __cplusplus
}
#endif
