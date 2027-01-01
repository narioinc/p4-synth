#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_util_mcp23017.h
 * @brief Opt-in Standalone MCP23017 16-bit I2C GPIO Expander Driver (DFRobot DFR0626 / P4-One).
 *
 * Supports 16-bit direction/pullup config, single-transaction 16-bit GPIOA+GPIOB reads,
 * and mirrored open-drain IA interrupts (IOCON.MIRROR=1 | ODR=1).
 */

#define P4_MCP23017_ADDR_BASE   0x20  /* 0x20..0x27 (DFR0626 all-OFF = 0x27, A0-ON = 0x26) */

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t addr;
} p4_mcp23017_t;

esp_err_t p4_mcp23017_init(p4_mcp23017_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz);
esp_err_t p4_mcp23017_deinit(p4_mcp23017_t *ctx);
esp_err_t p4_mcp23017_config_inputs(p4_mcp23017_t *ctx, uint16_t dir_mask, uint16_t pullup_mask);
esp_err_t p4_mcp23017_enable_mirrored_irq(p4_mcp23017_t *ctx, uint16_t int_mask, bool open_drain);
esp_err_t p4_mcp23017_read_gpio(p4_mcp23017_t *ctx, uint16_t *out_ab);
esp_err_t p4_mcp23017_write_gpio(p4_mcp23017_t *ctx, uint16_t val_ab);

#ifdef __cplusplus
}

namespace p4::utils {
class Mcp23017 {
public:
    Mcp23017() = default;
    ~Mcp23017() { deinit(); }
    esp_err_t init(i2c_master_bus_handle_t bus, uint8_t addr = P4_MCP23017_ADDR_BASE, uint32_t clk_hz = 400000) {
        return p4_mcp23017_init(&ctx_, bus, addr, clk_hz);
    }
    esp_err_t deinit() { return p4_mcp23017_deinit(&ctx_); }
    esp_err_t configInputs(uint16_t dir_mask = 0xFFFF, uint16_t pullup_mask = 0xFFFF) {
        return p4_mcp23017_config_inputs(&ctx_, dir_mask, pullup_mask);
    }
    esp_err_t enableMirroredIrq(uint16_t int_mask = 0xFFFF, bool open_drain = true) {
        return p4_mcp23017_enable_mirrored_irq(&ctx_, int_mask, open_drain);
    }
    esp_err_t readGpio(uint16_t &ab) { return p4_mcp23017_read_gpio(&ctx_, &ab); }
    esp_err_t writeGpio(uint16_t ab) { return p4_mcp23017_write_gpio(&ctx_, ab); }
private:
    p4_mcp23017_t ctx_{};
};
} // namespace p4::utils
#endif
