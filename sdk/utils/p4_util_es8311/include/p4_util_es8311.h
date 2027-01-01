#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_es8311.h
 * @brief Opt-in Standalone ES8311 Audio Codec + NS4150B Speaker PA Driver
 *        (Waveshare ESP32-P4-WIFI6-DEV-KIT & ESP32-P4-WIFI6-Touch-LCD-X).
 */

#define P4_ES8311_ADDR_DEFAULT  0x18

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    int8_t  pa_gpio;
    uint8_t volume_pct;
    bool    pa_enabled;
} p4_es8311_t;

esp_err_t p4_es8311_init(p4_es8311_t *ctx, i2c_master_bus_handle_t bus,
                         uint8_t i2c_addr, int8_t pa_gpio, uint32_t clk_hz);
esp_err_t p4_es8311_deinit(p4_es8311_t *ctx);
esp_err_t p4_es8311_set_volume(p4_es8311_t *ctx, uint8_t volume_pct);
esp_err_t p4_es8311_set_mute(p4_es8311_t *ctx, bool mute);
esp_err_t p4_es8311_set_pa(p4_es8311_t *ctx, bool enable);

#ifdef __cplusplus
}

namespace p4::utils {
class Es8311 {
public:
    Es8311() = default;
    ~Es8311() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_ES8311_ADDR_DEFAULT,
                   int8_t pa_gpio = 53, uint32_t clk_hz = 400000) {
        return p4_es8311_init(&ctx_, bus, addr, pa_gpio, clk_hz);
    }
    esp_err_t deinit() { return p4_es8311_deinit(&ctx_); }
    esp_err_t setVolume(uint8_t pct) { return p4_es8311_set_volume(&ctx_, pct); }
    esp_err_t setMute(bool mute) { return p4_es8311_set_mute(&ctx_, mute); }
    esp_err_t setSpeakerPa(bool enable) { return p4_es8311_set_pa(&ctx_, enable); }
private:
    p4_es8311_t ctx_{};
};
} // namespace p4::utils
#endif
