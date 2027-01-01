#include "p4_util_ina226.h"
#include <math.h>
#include <string.h>

#define REG_CONFIG   0x00
#define REG_SHUNT_V  0x01
#define REG_BUS_V    0x02
#define REG_MANUF_ID 0xFE

static esp_err_t wr_u16(p4_ina226_t *ctx, uint8_t reg, uint16_t val)
{
    uint8_t buf[3] = { reg, (uint8_t)(val >> 8), (uint8_t)(val & 0xFF) };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

static esp_err_t rd_u16(p4_ina226_t *ctx, uint8_t reg, uint16_t *out)
{
    uint8_t buf[2] = {0};
    esp_err_t err = i2c_master_transmit_receive(ctx->dev, &reg, 1, buf, 2, 50);
    if (err == ESP_OK) *out = ((uint16_t)buf[0] << 8) | (uint16_t)buf[1];
    return err;
}

esp_err_t p4_ina226_init(p4_ina226_t *ctx, i2c_master_bus_handle_t bus,
                         uint8_t i2c_addr, float shunt_ohms, uint32_t clk_hz)
{
    if (!ctx || !bus || shunt_ohms <= 0.0f) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr ? i2c_addr : P4_INA226_ADDR_TAB5;
    ctx->shunt_ohms = shunt_ohms;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    uint16_t mid = 0;
    err = rd_u16(ctx, REG_MANUF_ID, &mid);
    if (err != ESP_OK) return err;
    if (mid != 0x5449) return ESP_ERR_NOT_FOUND; /* TI "TI" */

    /* Continuous shunt + bus, 16-sample averaging, 1.1ms conversion time */
    return wr_u16(ctx, REG_CONFIG, 0x4527);
}

esp_err_t p4_ina226_deinit(p4_ina226_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_ina226_read(p4_ina226_t *ctx, p4_ina226_reading_t *out)
{
    if (!ctx || !ctx->dev || !out) return ESP_ERR_INVALID_ARG;
    uint16_t raw_bus = 0, raw_shunt = 0;
    esp_err_t err = rd_u16(ctx, REG_BUS_V, &raw_bus);
    if (err != ESP_OK) return err;
    err = rd_u16(ctx, REG_SHUNT_V, &raw_shunt);
    if (err != ESP_OK) return err;

    out->bus_voltage_v = (float)raw_bus * 0.00125f;
    out->shunt_mv      = (float)((int16_t)raw_shunt) * 0.0025f;
    out->current_ma    = out->shunt_mv / ctx->shunt_ohms;
    out->power_mw      = fabsf(out->bus_voltage_v * out->current_ma);

    float pct = (out->bus_voltage_v - 6.4f) / (8.4f - 6.4f) * 100.0f;
    out->batt_pct_2s = (pct < 0.0f) ? 0.0f : ((pct > 100.0f) ? 100.0f : pct);
    return ESP_OK;
}
