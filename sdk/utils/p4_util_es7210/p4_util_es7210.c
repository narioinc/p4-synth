#include "p4_util_es7210.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static esp_err_t wr_reg(p4_es7210_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

esp_err_t p4_es7210_init(p4_es7210_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr,
                         p4_es7210_gain_t mic_gain, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr ? i2c_addr : P4_ES7210_ADDR_DEFAULT;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    /* Reset & configure ES7210 for 16-bit I2S slave stereo/dual-mic capture */
    wr_reg(ctx, 0x00, 0xFF);
    vTaskDelay(pdMS_TO_TICKS(10));
    wr_reg(ctx, 0x00, 0x32);

    static const uint8_t seq[][2] = {
        { 0x09, 0x30 }, /* TIME_CONTROL0 */
        { 0x0A, 0x30 }, /* TIME_CONTROL1 */
        { 0x23, 0x2A }, /* ADC_HPF */
        { 0x22, 0x0A },
        { 0x21, 0x2A },
        { 0x20, 0x0A },
        { 0x08, 0x00 }, /* MODE_CONFIG: I2S slave */
        { 0x11, 0x60 }, /* SDP_INTERFACE1: 16-bit I2S */
        { 0x12, 0x00 }, /* SDP_INTERFACE2: normal I2S (non-TDM) */
        { 0x40, 0x42 }, /* ANALOG: power up */
        { 0x41, 0x70 }, /* MICBIAS12: 2.87V */
        { 0x42, 0x70 }, /* MICBIAS34: 2.87V */
        { 0x47, 0x08 }, /* MIC1_POWER */
        { 0x48, 0x08 }, /* MIC2_POWER */
        { 0x01, 0x00 }, /* CLOCK_OFF: enable all clocks */
        { 0x00, 0x71 }, /* RESET: run */
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        err = wr_reg(ctx, seq[i][0], seq[i][1]);
        if (err != ESP_OK) return err;
    }
    return p4_es7210_set_mic_gain(ctx, 0x03, mic_gain); /* MIC1 + MIC2 */
}

esp_err_t p4_es7210_deinit(p4_es7210_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    wr_reg(ctx, 0x01, 0x7F);
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_es7210_set_mic_gain(p4_es7210_t *ctx, uint8_t mic_mask, p4_es7210_gain_t gain)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    uint8_t val = (uint8_t)(0x10U | ((uint8_t)gain & 0x0FU)); /* bit 4 = gain enable */
    esp_err_t err = ESP_OK;
    for (uint8_t ch = 0; ch < 4; ch++) {
        if (mic_mask & (1U << ch)) {
            err = wr_reg(ctx, (uint8_t)(0x43U + ch), val);
            if (err != ESP_OK) return err;
        }
    }
    return ESP_OK;
}

esp_err_t p4_es7210_set_mute(p4_es7210_t *ctx, bool mute)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    return wr_reg(ctx, 0x15, mute ? 0x03 : 0x00);
}
