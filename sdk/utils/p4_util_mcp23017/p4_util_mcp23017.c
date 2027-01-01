#include "p4_util_mcp23017.h"
#include <string.h>

#define REG_IODIRA   0x00
#define REG_GPINTENA 0x04
#define REG_INTCONA  0x08
#define REG_IOCON    0x0A
#define REG_GPPUA    0x0C
#define REG_INTCAPA  0x10
#define REG_GPIOA    0x12

static esp_err_t wr16(p4_mcp23017_t *ctx, uint8_t reg, uint16_t val)
{
    uint8_t buf[3] = { reg, (uint8_t)(val & 0xFF), (uint8_t)(val >> 8) };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

static esp_err_t wr8(p4_mcp23017_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

esp_err_t p4_mcp23017_init(p4_mcp23017_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr ? i2c_addr : P4_MCP23017_ADDR_BASE;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    return i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
}

esp_err_t p4_mcp23017_deinit(p4_mcp23017_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_mcp23017_config_inputs(p4_mcp23017_t *ctx, uint16_t dir_mask, uint16_t pullup_mask)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    esp_err_t err = wr16(ctx, REG_IODIRA, dir_mask);
    if (err == ESP_OK) err = wr16(ctx, REG_GPPUA, pullup_mask);
    return err;
}

esp_err_t p4_mcp23017_enable_mirrored_irq(p4_mcp23017_t *ctx, uint16_t int_mask, bool open_drain)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    uint8_t iocon = (uint8_t)(0x40U | (open_drain ? 0x04U : 0x00U)); /* MIRROR | ODR */
    esp_err_t err = wr8(ctx, REG_IOCON, iocon);
    if (err == ESP_OK) err = wr16(ctx, REG_INTCONA, 0x0000); /* Compare vs previous */
    if (err == ESP_OK) err = wr16(ctx, REG_GPINTENA, int_mask);
    if (err == ESP_OK) {
        uint16_t dummy = 0;
        p4_mcp23017_read_gpio(ctx, &dummy); /* Clear any latched IRQ */
    }
    return err;
}

esp_err_t p4_mcp23017_read_gpio(p4_mcp23017_t *ctx, uint16_t *out_ab)
{
    if (!ctx || !ctx->dev || !out_ab) return ESP_ERR_INVALID_ARG;
    uint8_t reg = REG_GPIOA;
    uint8_t buf[2] = { 0xFF, 0xFF };
    esp_err_t err = i2c_master_transmit_receive(ctx->dev, &reg, 1, buf, 2, 50);
    if (err == ESP_OK) *out_ab = (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
    return err;
}

esp_err_t p4_mcp23017_write_gpio(p4_mcp23017_t *ctx, uint16_t val_ab)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    return wr16(ctx, REG_GPIOA, val_ab);
}
