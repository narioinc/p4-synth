#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_es7210.h
 * @brief Opt-in Everest ES7210 4-Channel I2S Audio ADC / Dual-Mic Front-End Driver.
 *
 * Used on both M5Stack Tab5 and Waveshare ESP32-P4-WIFI6-Touch-LCD-X boards for
 * dual-microphone capture, vocoder input, live audio sampling, and AEC.
 */

#define P4_ES7210_ADDR_DEFAULT  0x40  /* AD1=0, AD0=0 */
#define P4_ES7210_ADDR_41       0x41

typedef enum {
    P4_ES7210_GAIN_0DB   = 0x00,
    P4_ES7210_GAIN_6DB   = 0x02,
    P4_ES7210_GAIN_12DB  = 0x04,
    P4_ES7210_GAIN_18DB  = 0x06,
    P4_ES7210_GAIN_24DB  = 0x08,
    P4_ES7210_GAIN_30DB  = 0x0A,
    P4_ES7210_GAIN_36DB  = 0x0C,
} p4_es7210_gain_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
} p4_es7210_t;

esp_err_t p4_es7210_init(p4_es7210_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr,
                         p4_es7210_gain_t mic_gain, uint32_t clk_hz);
esp_err_t p4_es7210_deinit(p4_es7210_t *ctx);
esp_err_t p4_es7210_set_mic_gain(p4_es7210_t *ctx, uint8_t mic_mask, p4_es7210_gain_t gain);
esp_err_t p4_es7210_set_mute(p4_es7210_t *ctx, bool mute);

#ifdef __cplusplus
}

namespace p4::utils {
class Es7210 {
public:
    Es7210() = default;
    ~Es7210() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_ES7210_ADDR_DEFAULT,
                   p4_es7210_gain_t gain = P4_ES7210_GAIN_24DB, uint32_t clk_hz = 400000) {
        return p4_es7210_init(&ctx_, bus, addr, gain, clk_hz);
    }
    esp_err_t deinit() { return p4_es7210_deinit(&ctx_); }
    esp_err_t setMicGain(uint8_t mic_mask, p4_es7210_gain_t gain) {
        return p4_es7210_set_mic_gain(&ctx_, mic_mask, gain);
    }
    esp_err_t setMute(bool mute) { return p4_es7210_set_mute(&ctx_, mute); }
private:
    p4_es7210_t ctx_{};
};
} // namespace p4::utils
#endif
