#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_es8388.h
 * @brief Opt-in Everest ES8388 24-bit Stereo Audio Codec Driver (M5Stack Tab5).
 *
 * Configures stereo I2S 16-bit DAC playback (LOUT1/ROUT1 headphone + LOUT2/ROUT2 speaker PA)
 * and optional stereo ADC line/mic capture.
 */

#define P4_ES8388_ADDR_DEFAULT  0x10  /* CE = GND (M5Stack Tab5) */
#define P4_ES8388_ADDR_ALT      0x11  /* CE = VDD */

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    uint8_t volume_pct;
    bool    muted;
} p4_es8388_t;

esp_err_t p4_es8388_init(p4_es8388_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz);
esp_err_t p4_es8388_deinit(p4_es8388_t *ctx);
esp_err_t p4_es8388_set_volume(p4_es8388_t *ctx, uint8_t volume_pct);
esp_err_t p4_es8388_set_mute(p4_es8388_t *ctx, bool mute);

#ifdef __cplusplus
}

namespace p4::utils {
class Es8388 {
public:
    Es8388() = default;
    ~Es8388() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_ES8388_ADDR_DEFAULT, uint32_t clk_hz = 400000) {
        return p4_es8388_init(&ctx_, bus, addr, clk_hz);
    }
    esp_err_t deinit() { return p4_es8388_deinit(&ctx_); }
    esp_err_t setVolume(uint8_t pct) { return p4_es8388_set_volume(&ctx_, pct); }
    esp_err_t setMute(bool mute) { return p4_es8388_set_mute(&ctx_, mute); }
private:
    p4_es8388_t ctx_{};
};
} // namespace p4::utils
#endif
