#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_rx8130.h
 * @brief Opt-in Epson RX8130CE I2C Real-Time Clock Driver (M5Stack Tab5).
 */

#define P4_RX8130_ADDR  0x32

typedef struct {
    uint16_t year;    /* 2000..2099 */
    uint8_t  month;   /* 1..12 */
    uint8_t  day;     /* 1..31 */
    uint8_t  weekday; /* 0..6 (Sun..Sat) */
    uint8_t  hour;    /* 0..23 */
    uint8_t  minute;  /* 0..59 */
    uint8_t  second;  /* 0..59 */
} p4_rx8130_time_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
} p4_rx8130_t;

esp_err_t p4_rx8130_init(p4_rx8130_t *ctx, i2c_master_bus_handle_t bus, uint32_t clk_hz);
esp_err_t p4_rx8130_deinit(p4_rx8130_t *ctx);
esp_err_t p4_rx8130_get_time(p4_rx8130_t *ctx, p4_rx8130_time_t *out);
esp_err_t p4_rx8130_set_time(p4_rx8130_t *ctx, const p4_rx8130_time_t *t);

#ifdef __cplusplus
}

namespace p4::utils {
class Rx8130 {
public:
    Rx8130() = default;
    ~Rx8130() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint32_t clk_hz = 400000) {
        return p4_rx8130_init(&ctx_, bus, clk_hz);
    }
    esp_err_t deinit() { return p4_rx8130_deinit(&ctx_); }
    esp_err_t getTime(p4_rx8130_time_t &t) { return p4_rx8130_get_time(&ctx_, &t); }
    esp_err_t setTime(const p4_rx8130_time_t &t) { return p4_rx8130_set_time(&ctx_, &t); }
private:
    p4_rx8130_t ctx_{};
};
} // namespace p4::utils
#endif
