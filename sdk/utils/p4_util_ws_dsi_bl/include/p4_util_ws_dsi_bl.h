#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_ws_dsi_bl.h
 * @brief Opt-in Waveshare 7-DSI-TOUCH-A Companion MCU (0x45) Backlight & Panel Reset Helper.
 *
 * Controls panel/touch reset (regs 0x85/0x86) and PWM backlight brightness (reg 0x96) over I2C0.
 */

#define P4_WS_DSI_MCU_ADDR  0x45

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    uint8_t brightness_pct;
} p4_ws_dsi_bl_t;

esp_err_t p4_ws_dsi_bl_init(p4_ws_dsi_bl_t *ctx, i2c_master_bus_handle_t bus, uint32_t clk_hz);
esp_err_t p4_ws_dsi_bl_deinit(p4_ws_dsi_bl_t *ctx);
esp_err_t p4_ws_dsi_bl_reset_panel(p4_ws_dsi_bl_t *ctx);
esp_err_t p4_ws_dsi_bl_set_brightness(p4_ws_dsi_bl_t *ctx, uint8_t pct);

#ifdef __cplusplus
}

namespace p4::utils {
class WsDsiBacklight {
public:
    WsDsiBacklight() = default;
    ~WsDsiBacklight() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint32_t clk_hz = 400000) {
        return p4_ws_dsi_bl_init(&ctx_, bus, clk_hz);
    }
    esp_err_t deinit() { return p4_ws_dsi_bl_deinit(&ctx_); }
    esp_err_t resetPanel() { return p4_ws_dsi_bl_reset_panel(&ctx_); }
    esp_err_t setBrightness(uint8_t pct) { return p4_ws_dsi_bl_set_brightness(&ctx_, pct); }
private:
    p4_ws_dsi_bl_t ctx_{};
};
} // namespace p4::utils
#endif
