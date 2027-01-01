#include "p4_util_bmi270.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <math.h>
#include <string.h>

#define REG_CHIP_ID    0x00
#define REG_DATA_8     0x0C  /* ACC_X_LSB..GYR_Z_MSB (12 contiguous bytes) */
#define REG_ACC_CONF   0x40
#define REG_ACC_RANGE  0x41
#define REG_GYR_CONF   0x42
#define REG_GYR_RANGE  0x43
#define REG_PWR_CONF   0x7C
#define REG_PWR_CTRL   0x7D
#define REG_CMD        0x7E

static esp_err_t wr_reg(p4_bmi270_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

static esp_err_t rd_regs(p4_bmi270_t *ctx, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_master_transmit_receive(ctx->dev, &reg, 1, buf, len, 50);
}

esp_err_t p4_bmi270_init(p4_bmi270_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr ? i2c_addr : P4_BMI270_ADDR_DEFAULT;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    uint8_t chip_id = 0;
    err = rd_regs(ctx, REG_CHIP_ID, &chip_id, 1);
    if (err != ESP_OK) return err;
    if (chip_id != P4_BMI270_CHIP_ID) return ESP_ERR_NOT_FOUND;

    /* Exit advanced power save, enable Accel + Gyro + Temp in normal performance mode */
    wr_reg(ctx, REG_PWR_CONF,  0x00);
    vTaskDelay(pdMS_TO_TICKS(2));
    wr_reg(ctx, REG_PWR_CTRL,  0x0E); /* AUX=0, GYR=1, ACC=1, TEMP=1 */
    wr_reg(ctx, REG_ACC_CONF,  0xA8); /* 100 Hz, normal filter, perf mode */
    wr_reg(ctx, REG_ACC_RANGE, 0x01); /* ±4g (8192 LSB/g) */
    wr_reg(ctx, REG_GYR_CONF,  0xA9); /* 200 Hz, normal filter, perf mode */
    wr_reg(ctx, REG_GYR_RANGE, 0x02); /* ±500 dps (65.536 LSB/dps) */

    ctx->accel_scale = 1.0f / 8192.0f;
    ctx->gyro_scale  = 1.0f / 65.536f;
    return ESP_OK;
}

esp_err_t p4_bmi270_deinit(p4_bmi270_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_bmi270_read(p4_bmi270_t *ctx, p4_bmi270_sample_t *out)
{
    if (!ctx || !ctx->dev || !out) return ESP_ERR_INVALID_ARG;
    uint8_t raw[12] = {0};
    esp_err_t err = rd_regs(ctx, REG_DATA_8, raw, sizeof(raw));
    if (err != ESP_OK) return err;

    int16_t ax = (int16_t)((uint16_t)raw[0]  | ((uint16_t)raw[1]  << 8));
    int16_t ay = (int16_t)((uint16_t)raw[2]  | ((uint16_t)raw[3]  << 8));
    int16_t az = (int16_t)((uint16_t)raw[4]  | ((uint16_t)raw[5]  << 8));
    int16_t gx = (int16_t)((uint16_t)raw[6]  | ((uint16_t)raw[7]  << 8));
    int16_t gy = (int16_t)((uint16_t)raw[8]  | ((uint16_t)raw[9]  << 8));
    int16_t gz = (int16_t)((uint16_t)raw[10] | ((uint16_t)raw[11] << 8));

    out->ax_g   = (float)ax * ctx->accel_scale;
    out->ay_g   = (float)ay * ctx->accel_scale;
    out->az_g   = (float)az * ctx->accel_scale;
    out->gx_dps = (float)gx * ctx->gyro_scale;
    out->gy_dps = (float)gy * ctx->gyro_scale;
    out->gz_dps = (float)gz * ctx->gyro_scale;

    const float rad2deg = 57.2957795f;
    out->roll_deg  = atan2f(out->ay_g, out->az_g) * rad2deg;
    out->pitch_deg = atan2f(-out->ax_g, sqrtf(out->ay_g * out->ay_g + out->az_g * out->az_g)) * rad2deg;

    /* Normalized ±45 deg -> [-1..+1] synth modulation outputs */
    float mx = out->roll_deg  / 45.0f;
    float my = out->pitch_deg / 45.0f;
    out->mod_x = (mx < -1.0f) ? -1.0f : ((mx > 1.0f) ? 1.0f : mx);
    out->mod_y = (my < -1.0f) ? -1.0f : ((my > 1.0f) ? 1.0f : my);
    return ESP_OK;
}
