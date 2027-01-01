#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_gt9xx.h
 * @brief Opt-in Goodix GT911 / GT9271 Multi-Touch I2C Helper (Tab5 & Waveshare P4-Touch-LCD-X).
 *
 * Auto-probes 0x5D and 0x14, reads product ID ("911"/"9271"), and polls up to 10 touch points.
 */

#define P4_GT9XX_ADDR_PRIMARY   0x5D
#define P4_GT9XX_ADDR_ALT       0x14
#define P4_GT9XX_MAX_POINTS     10

typedef struct {
    uint8_t  id;
    uint16_t x;
    uint16_t y;
    uint16_t size;
} p4_gt9xx_point_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
    char    product_id[5];
    uint16_t max_x;
    uint16_t max_y;
} p4_gt9xx_t;

esp_err_t p4_gt9xx_init(p4_gt9xx_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz);
esp_err_t p4_gt9xx_deinit(p4_gt9xx_t *ctx);
esp_err_t p4_gt9xx_read_points(p4_gt9xx_t *ctx, p4_gt9xx_point_t *pts, uint8_t max_pts, uint8_t *out_count);

#ifdef __cplusplus
}

namespace p4::utils {
class Gt9xx {
public:
    Gt9xx() = default;
    ~Gt9xx() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = 0, uint32_t clk_hz = 400000) {
        return p4_gt9xx_init(&ctx_, bus, addr, clk_hz);
    }
    esp_err_t deinit() { return p4_gt9xx_deinit(&ctx_); }
    esp_err_t readPoints(p4_gt9xx_point_t *pts, uint8_t max_pts, uint8_t &count) {
        return p4_gt9xx_read_points(&ctx_, pts, max_pts, &count);
    }
    const char *productId() const { return ctx_.product_id; }
    uint16_t maxX() const { return ctx_.max_x; }
    uint16_t maxY() const { return ctx_.max_y; }
private:
    p4_gt9xx_t ctx_{};
};
} // namespace p4::utils
#endif
