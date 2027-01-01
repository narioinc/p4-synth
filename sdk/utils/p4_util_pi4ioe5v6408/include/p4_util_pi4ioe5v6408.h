#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_pi4ioe5v6408.h
 * @brief Opt-in PI4IOE5V6408 8-bit I2C GPIO Expander Driver (M5Stack Tab5 dual expanders).
 *
 * Typical M5Stack Tab5 addresses: 0x43 (IOE0: power/LCD/PA enables) and 0x44 (IOE1: Wi-Fi/USB/charge).
 * Zero dependency on Layer 1 SDK — only compiled when explicitly added to EXTRA_COMPONENT_DIRS.
 */

#define P4_PI4IOE_ADDR_LOW   0x43  /* ADDR pin = GND (Tab5 Expander 0) */
#define P4_PI4IOE_ADDR_HIGH  0x44  /* ADDR pin = VDD (Tab5 Expander 1) */

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    uint8_t dir_cache;    /* 1 = output, 0 = input */
    uint8_t out_cache;    /* output latch */
    uint8_t pull_en_cache;
    uint8_t pull_sel_cache;
} p4_pi4ioe_t;

esp_err_t p4_pi4ioe_init(p4_pi4ioe_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz);
esp_err_t p4_pi4ioe_deinit(p4_pi4ioe_t *ctx);
esp_err_t p4_pi4ioe_read_device_id(p4_pi4ioe_t *ctx, uint8_t *out_id);
esp_err_t p4_pi4ioe_set_direction(p4_pi4ioe_t *ctx, uint8_t pin, bool is_output);
esp_err_t p4_pi4ioe_set_pull(p4_pi4ioe_t *ctx, uint8_t pin, bool enable, bool pull_up);
esp_err_t p4_pi4ioe_set_high_z(p4_pi4ioe_t *ctx, uint8_t pin, bool high_z);
esp_err_t p4_pi4ioe_write_pin(p4_pi4ioe_t *ctx, uint8_t pin, bool level);
esp_err_t p4_pi4ioe_read_pin(p4_pi4ioe_t *ctx, uint8_t pin, bool *out_level);
esp_err_t p4_pi4ioe_read_port(p4_pi4ioe_t *ctx, uint8_t *out_mask);

#ifdef __cplusplus
}

namespace p4::utils {
class Pi4ioe5v6408 {
public:
    Pi4ioe5v6408() = default;
    ~Pi4ioe5v6408() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_PI4IOE_ADDR_LOW, uint32_t clk_hz = 400000) {
        return p4_pi4ioe_init(&ctx_, bus, addr, clk_hz);
    }
    esp_err_t deinit() { return p4_pi4ioe_deinit(&ctx_); }
    esp_err_t setDirection(uint8_t pin, bool is_output) { return p4_pi4ioe_set_direction(&ctx_, pin, is_output); }
    esp_err_t setPull(uint8_t pin, bool enable, bool pull_up) { return p4_pi4ioe_set_pull(&ctx_, pin, enable, pull_up); }
    esp_err_t writePin(uint8_t pin, bool level) { return p4_pi4ioe_write_pin(&ctx_, pin, level); }
    esp_err_t readPin(uint8_t pin, bool &level) { return p4_pi4ioe_read_pin(&ctx_, pin, &level); }
    esp_err_t readPort(uint8_t &mask) { return p4_pi4ioe_read_port(&ctx_, &mask); }
private:
    p4_pi4ioe_t ctx_{};
};
} // namespace p4::utils
#endif
