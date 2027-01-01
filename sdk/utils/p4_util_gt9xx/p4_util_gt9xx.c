#include "p4_util_gt9xx.h"
#include <string.h>

#define REG_PRODUCT_ID  0x8140
#define REG_STATUS      0x814E
#define REG_POINT_1     0x814F

static esp_err_t rd_reg16(p4_gt9xx_t *ctx, uint16_t reg, uint8_t *buf, size_t len)
{
    uint8_t r[2] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF) };
    return i2c_master_transmit_receive(ctx->dev, r, 2, buf, len, 50);
}

static esp_err_t wr_reg16_u8(p4_gt9xx_t *ctx, uint16_t reg, uint8_t val)
{
    uint8_t buf[3] = { (uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF), val };
    return i2c_master_transmit(ctx->dev, buf, 3, 50);
}

esp_err_t p4_gt9xx_init(p4_gt9xx_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));

    uint8_t chosen = i2c_addr;
    if (chosen == 0) {
        if (i2c_master_probe(bus, P4_GT9XX_ADDR_PRIMARY, 25) == ESP_OK)      chosen = P4_GT9XX_ADDR_PRIMARY;
        else if (i2c_master_probe(bus, P4_GT9XX_ADDR_ALT, 25) == ESP_OK)     chosen = P4_GT9XX_ADDR_ALT;
        else return ESP_ERR_NOT_FOUND;
    }
    ctx->addr = chosen;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = chosen,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    uint8_t info[11] = {0};
    err = rd_reg16(ctx, REG_PRODUCT_ID, info, sizeof(info));
    if (err != ESP_OK) return err;

    memcpy(ctx->product_id, info, 4);
    ctx->product_id[4] = '\0';
    ctx->max_x = (uint16_t)info[6] | ((uint16_t)info[7] << 8);
    ctx->max_y = (uint16_t)info[8] | ((uint16_t)info[9] << 8);
    return ESP_OK;
}

esp_err_t p4_gt9xx_deinit(p4_gt9xx_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_gt9xx_read_points(p4_gt9xx_t *ctx, p4_gt9xx_point_t *pts, uint8_t max_pts, uint8_t *out_count)
{
    if (!ctx || !ctx->dev || !pts || !out_count) return ESP_ERR_INVALID_ARG;
    *out_count = 0;

    uint8_t st = 0;
    esp_err_t err = rd_reg16(ctx, REG_STATUS, &st, 1);
    if (err != ESP_OK) return err;
    if ((st & 0x80U) == 0) return ESP_OK; /* No new frame ready */

    uint8_t cnt = st & 0x0FU;
    if (cnt > P4_GT9XX_MAX_POINTS) cnt = P4_GT9XX_MAX_POINTS;
    if (cnt > max_pts) cnt = max_pts;

    if (cnt > 0) {
        uint8_t raw[P4_GT9XX_MAX_POINTS * 8];
        err = rd_reg16(ctx, REG_POINT_1, raw, cnt * 8u);
        if (err == ESP_OK) {
            for (uint8_t i = 0; i < cnt; i++) {
                const uint8_t *p = &raw[i * 8u];
                pts[i].id   = p[0];
                pts[i].x    = (uint16_t)p[1] | ((uint16_t)p[2] << 8);
                pts[i].y    = (uint16_t)p[3] | ((uint16_t)p[4] << 8);
                pts[i].size = (uint16_t)p[5] | ((uint16_t)p[6] << 8);
            }
            *out_count = cnt;
        }
    }

    wr_reg16_u8(ctx, REG_STATUS, 0x00);
    return err;
}
