#include "p4_util_ws_dsi_bl.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static esp_err_t wr_reg(p4_ws_dsi_bl_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

esp_err_t p4_ws_dsi_bl_init(p4_ws_dsi_bl_t *ctx, i2c_master_bus_handle_t bus, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = P4_WS_DSI_MCU_ADDR;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    return i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
}

esp_err_t p4_ws_dsi_bl_deinit(p4_ws_dsi_bl_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_ws_dsi_bl_reset_panel(p4_ws_dsi_bl_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    esp_err_t err = wr_reg(ctx, 0x85, 0x00);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(20));
    err = wr_reg(ctx, 0x85, 0x01);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(20));
    return wr_reg(ctx, 0x86, 0x01);
}

esp_err_t p4_ws_dsi_bl_set_brightness(p4_ws_dsi_bl_t *ctx, uint8_t pct)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    if (pct > 100) pct = 100;
    ctx->brightness_pct = pct;
    uint8_t duty = (uint8_t)(((uint32_t)pct * 255u) / 100u);
    return wr_reg(ctx, 0x96, duty);
}
