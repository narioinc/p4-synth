#include "p4_util_pi4ioe5v6408.h"
#include <string.h>

/* PI4IOE5V6408 Register Map */
#define REG_DEV_ID_CTRL   0x01
#define REG_IO_DIR        0x03  /* 1 = output, 0 = input */
#define REG_OUT_STATE     0x05
#define REG_OUT_HIGH_Z    0x07  /* 1 = High-Z, 0 = active push-pull */
#define REG_INPUT_DEF     0x09
#define REG_PULL_EN       0x0B
#define REG_PULL_SEL      0x0D  /* 1 = pull-up, 0 = pull-down */
#define REG_INPUT_STATUS  0x0F
#define REG_IRQ_MASK      0x11
#define REG_IRQ_STATUS    0x13

static esp_err_t wr_reg(p4_pi4ioe_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

static esp_err_t rd_reg(p4_pi4ioe_t *ctx, uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(ctx->dev, &reg, 1, val, 1, 50);
}

esp_err_t p4_pi4ioe_init(p4_pi4ioe_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = i2c_addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    /* Read current hardware register state into caches */
    err = rd_reg(ctx, REG_IO_DIR, &ctx->dir_cache);
    if (err != ESP_OK) return err;
    rd_reg(ctx, REG_OUT_STATE, &ctx->out_cache);
    rd_reg(ctx, REG_PULL_EN,   &ctx->pull_en_cache);
    rd_reg(ctx, REG_PULL_SEL,  &ctx->pull_sel_cache);
    return ESP_OK;
}

esp_err_t p4_pi4ioe_deinit(p4_pi4ioe_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_pi4ioe_read_device_id(p4_pi4ioe_t *ctx, uint8_t *out_id)
{
    if (!ctx || !ctx->dev || !out_id) return ESP_ERR_INVALID_ARG;
    return rd_reg(ctx, REG_DEV_ID_CTRL, out_id);
}

esp_err_t p4_pi4ioe_set_direction(p4_pi4ioe_t *ctx, uint8_t pin, bool is_output)
{
    if (!ctx || !ctx->dev || pin > 7) return ESP_ERR_INVALID_ARG;
    if (is_output) ctx->dir_cache |=  (uint8_t)(1U << pin);
    else           ctx->dir_cache &= (uint8_t)~(1U << pin);
    esp_err_t err = wr_reg(ctx, REG_IO_DIR, ctx->dir_cache);
    if (err == ESP_OK && is_output) {
        /* Clear High-Z bit when enabling output */
        err = p4_pi4ioe_set_high_z(ctx, pin, false);
    }
    return err;
}

esp_err_t p4_pi4ioe_set_high_z(p4_pi4ioe_t *ctx, uint8_t pin, bool high_z)
{
    if (!ctx || !ctx->dev || pin > 7) return ESP_ERR_INVALID_ARG;
    uint8_t hz = 0;
    esp_err_t err = rd_reg(ctx, REG_OUT_HIGH_Z, &hz);
    if (err != ESP_OK) return err;
    if (high_z) hz |=  (uint8_t)(1U << pin);
    else        hz &= (uint8_t)~(1U << pin);
    return wr_reg(ctx, REG_OUT_HIGH_Z, hz);
}

esp_err_t p4_pi4ioe_set_pull(p4_pi4ioe_t *ctx, uint8_t pin, bool enable, bool pull_up)
{
    if (!ctx || !ctx->dev || pin > 7) return ESP_ERR_INVALID_ARG;
    if (enable)  ctx->pull_en_cache  |=  (uint8_t)(1U << pin);
    else         ctx->pull_en_cache  &= (uint8_t)~(1U << pin);
    if (pull_up) ctx->pull_sel_cache |=  (uint8_t)(1U << pin);
    else         ctx->pull_sel_cache &= (uint8_t)~(1U << pin);
    esp_err_t err = wr_reg(ctx, REG_PULL_SEL, ctx->pull_sel_cache);
    if (err != ESP_OK) return err;
    return wr_reg(ctx, REG_PULL_EN, ctx->pull_en_cache);
}

esp_err_t p4_pi4ioe_write_pin(p4_pi4ioe_t *ctx, uint8_t pin, bool level)
{
    if (!ctx || !ctx->dev || pin > 7) return ESP_ERR_INVALID_ARG;
    if (level) ctx->out_cache |=  (uint8_t)(1U << pin);
    else       ctx->out_cache &= (uint8_t)~(1U << pin);
    return wr_reg(ctx, REG_OUT_STATE, ctx->out_cache);
}

esp_err_t p4_pi4ioe_read_pin(p4_pi4ioe_t *ctx, uint8_t pin, bool *out_level)
{
    if (!ctx || !ctx->dev || !out_level || pin > 7) return ESP_ERR_INVALID_ARG;
    uint8_t mask = 0;
    esp_err_t err = rd_reg(ctx, REG_INPUT_STATUS, &mask);
    if (err == ESP_OK) *out_level = ((mask >> pin) & 1U) != 0;
    return err;
}

esp_err_t p4_pi4ioe_read_port(p4_pi4ioe_t *ctx, uint8_t *out_mask)
{
    if (!ctx || !ctx->dev || !out_mask) return ESP_ERR_INVALID_ARG;
    return rd_reg(ctx, REG_INPUT_STATUS, out_mask);
}
