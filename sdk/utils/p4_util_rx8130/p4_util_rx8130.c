#include "p4_util_rx8130.h"
#include <string.h>

#define REG_SEC    0x10  /* 0x10..0x16: SEC, MIN, HOUR, WEEK, DAY, MONTH, YEAR */
#define REG_FLAG   0x1E
#define REG_CTRL0  0x1F

static inline uint8_t bcd2bin(uint8_t b) { return (uint8_t)(((b >> 4) * 10u) + (b & 0x0Fu)); }
static inline uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10u) << 4) | (v % 10u)); }

esp_err_t p4_rx8130_init(p4_rx8130_t *ctx, i2c_master_bus_handle_t bus, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = P4_RX8130_ADDR;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    /* Clear STOP bit in CTRL0 and VLF flag if battery was swapped */
    uint8_t clr_ctrl[2] = { REG_CTRL0, 0x00 };
    return i2c_master_transmit(ctx->dev, clr_ctrl, sizeof(clr_ctrl), 50);
}

esp_err_t p4_rx8130_deinit(p4_rx8130_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_rx8130_get_time(p4_rx8130_t *ctx, p4_rx8130_time_t *out)
{
    if (!ctx || !ctx->dev || !out) return ESP_ERR_INVALID_ARG;
    uint8_t reg = REG_SEC;
    uint8_t b[7] = {0};
    esp_err_t err = i2c_master_transmit_receive(ctx->dev, &reg, 1, b, sizeof(b), 50);
    if (err != ESP_OK) return err;

    out->second = bcd2bin(b[0] & 0x7F);
    out->minute = bcd2bin(b[1] & 0x7F);
    out->hour   = bcd2bin(b[2] & 0x3F);
    uint8_t wd = 0;
    for (uint8_t i = 0; i < 7; i++) {
        if (b[3] & (1U << i)) { wd = i; break; }
    }
    out->weekday = wd;
    out->day     = bcd2bin(b[4] & 0x3F);
    out->month   = bcd2bin(b[5] & 0x1F);
    out->year    = (uint16_t)(2000u + bcd2bin(b[6]));
    return ESP_OK;
}

esp_err_t p4_rx8130_set_time(p4_rx8130_t *ctx, const p4_rx8130_time_t *t)
{
    if (!ctx || !ctx->dev || !t) return ESP_ERR_INVALID_ARG;
    uint8_t yr = (t->year >= 2000) ? (uint8_t)(t->year - 2000) : 0;
    uint8_t stop[2]  = { REG_CTRL0, 0x40 }; /* STOP=1 while writing */
    uint8_t start[2] = { REG_CTRL0, 0x00 };
    uint8_t buf[8] = {
        REG_SEC,
        bin2bcd(t->second % 60),
        bin2bcd(t->minute % 60),
        bin2bcd(t->hour % 24),
        (uint8_t)(1U << (t->weekday % 7)),
        bin2bcd(t->day),
        bin2bcd(t->month),
        bin2bcd(yr),
    };
    i2c_master_transmit(ctx->dev, stop, sizeof(stop), 50);
    esp_err_t err = i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
    i2c_master_transmit(ctx->dev, start, sizeof(start), 50);
    return err;
}
