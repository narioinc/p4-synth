#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_ina226.h
 * @brief Opt-in INA226 16-bit I2C Voltage / Current / Power Monitor (M5Stack Tab5 battery telemetry).
 */

#define P4_INA226_ADDR_TAB5     0x41

typedef struct {
    float bus_voltage_v;    /* Bus voltage in Volts (1.25 mV/LSB) */
    float shunt_mv;         /* Shunt voltage in mV (2.5 uV/LSB) */
    float current_ma;       /* Signed current in mA (+ = discharge / - = charge depending on wiring) */
    float power_mw;         /* Instantaneous power in mW */
    float batt_pct_2s;      /* Estimated 2S Li-Ion / NP-F550 percentage (6.4V..8.4V) */
} p4_ina226_reading_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    float shunt_ohms;
} p4_ina226_t;

esp_err_t p4_ina226_init(p4_ina226_t *ctx, i2c_master_bus_handle_t bus,
                         uint8_t i2c_addr, float shunt_ohms, uint32_t clk_hz);
esp_err_t p4_ina226_deinit(p4_ina226_t *ctx);
esp_err_t p4_ina226_read(p4_ina226_t *ctx, p4_ina226_reading_t *out);

#ifdef __cplusplus
}

namespace p4::utils {
class Ina226 {
public:
    Ina226() = default;
    ~Ina226() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_INA226_ADDR_TAB5,
                   float shunt_ohms = 0.005f, uint32_t clk_hz = 400000) {
        return p4_ina226_init(&ctx_, bus, addr, shunt_ohms, clk_hz);
    }
    esp_err_t deinit() { return p4_ina226_deinit(&ctx_); }
    esp_err_t read(p4_ina226_reading_t &r) { return p4_ina226_read(&ctx_, &r); }
private:
    p4_ina226_t ctx_{};
};
} // namespace p4::utils
#endif
