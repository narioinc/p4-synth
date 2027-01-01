#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_bmi270.h
 * @brief Opt-in BMI270 6-Axis IMU Driver (M5Stack Tab5) with Tilt/Roll/Pitch Synth Mod Helpers.
 *
 * Reads 16-bit accelerometer (g) and gyroscope (deg/s) over I2C, plus normalized
 * tilt_x / tilt_y [-1..+1] helpers for expressive tilt-to-filter / gyro-vibrato modulation.
 */

#define P4_BMI270_ADDR_DEFAULT  0x68  /* SDO = GND (M5Stack Tab5) */
#define P4_BMI270_ADDR_ALT      0x69  /* SDO = VDD */
#define P4_BMI270_CHIP_ID       0x24

typedef struct {
    float ax_g, ay_g, az_g;          /* Accelerometer in g (±4g default) */
    float gx_dps, gy_dps, gz_dps;    /* Gyroscope in deg/s (±500 dps default) */
    float pitch_deg;                 /* Computed pitch [-90..+90] */
    float roll_deg;                  /* Computed roll [-180..+180] */
    float mod_x;                     /* Normalized [-1..+1] for synth modulation */
    float mod_y;                     /* Normalized [-1..+1] for synth modulation */
} p4_bmi270_sample_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    float accel_scale;
    float gyro_scale;
} p4_bmi270_t;

esp_err_t p4_bmi270_init(p4_bmi270_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz);
esp_err_t p4_bmi270_deinit(p4_bmi270_t *ctx);
esp_err_t p4_bmi270_read(p4_bmi270_t *ctx, p4_bmi270_sample_t *out);

#ifdef __cplusplus
}

namespace p4::utils {
class Bmi270 {
public:
    Bmi270() = default;
    ~Bmi270() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_BMI270_ADDR_DEFAULT, uint32_t clk_hz = 400000) {
        return p4_bmi270_init(&ctx_, bus, addr, clk_hz);
    }
    esp_err_t deinit() { return p4_bmi270_deinit(&ctx_); }
    esp_err_t read(p4_bmi270_sample_t &sample) { return p4_bmi270_read(&ctx_, &sample); }
private:
    p4_bmi270_t ctx_{};
};
} // namespace p4::utils
#endif
