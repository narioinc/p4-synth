#include "p4_util_es8311.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static esp_err_t wr_reg(p4_es8311_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

esp_err_t p4_es8311_init(p4_es8311_t *ctx, i2c_master_bus_handle_t bus,
                         uint8_t i2c_addr, int8_t pa_gpio, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr    = i2c_addr ? i2c_addr : P4_ES8311_ADDR_DEFAULT;
    ctx->pa_gpio = pa_gpio;

    if (pa_gpio >= 0) {
        gpio_config_t gc = {
            .pin_bit_mask = (1ULL << (uint32_t)pa_gpio),
            .mode         = GPIO_MODE_OUTPUT,
            .pull_up_en   = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };
        gpio_config(&gc);
        gpio_set_level((gpio_num_t)pa_gpio, 0);
    }

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    /* Reset & configure ES8311 for 48 kHz 16-bit I2S slave DAC playback (MCLK = 256*Fs) */
    wr_reg(ctx, 0x00, 0x1F);
    vTaskDelay(pdMS_TO_TICKS(10));
    wr_reg(ctx, 0x00, 0x80);

    static const uint8_t seq[][2] = {
        { 0x01, 0x3F }, /* CLK_MANAGER: MCLK from pin */
        { 0x02, 0x00 }, /* MULT_PRE = 1 */
        { 0x03, 0x10 }, /* FS_MODE */
        { 0x04, 0x10 }, /* DAC_OSR */
        { 0x05, 0x00 }, /* CLK_DIV */
        { 0x06, 0x03 }, /* BCLK_DIV */
        { 0x07, 0x00 },
        { 0x08, 0xFF },
        { 0x09, 0x0C }, /* SDP_IN: 16-bit I2S */
        { 0x0A, 0x0C }, /* SDP_OUT: 16-bit I2S */
        { 0x0D, 0x01 }, /* SYSTEM: power up analog */
        { 0x0E, 0x02 }, /* SYSTEM: enable PGA/ADC bias */
        { 0x12, 0x00 }, /* SYSTEM: power up DAC */
        { 0x13, 0x10 }, /* SYSTEM: enable output to HP/SPK drive */
        { 0x1C, 0x6A }, /* ADC_EQUALIZER */
        { 0x37, 0x08 }, /* DAC_RAMPRATE */
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        err = wr_reg(ctx, seq[i][0], seq[i][1]);
        if (err != ESP_OK) return err;
    }
    return p4_es8311_set_volume(ctx, 80);
}

esp_err_t p4_es8311_deinit(p4_es8311_t *ctx)
{
    if (!ctx) return ESP_OK;
    if (ctx->pa_gpio >= 0) gpio_set_level((gpio_num_t)ctx->pa_gpio, 0);
    if (!ctx->dev) return ESP_OK;
    wr_reg(ctx, 0x00, 0x1F);
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_es8311_set_volume(p4_es8311_t *ctx, uint8_t volume_pct)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    if (volume_pct > 100) volume_pct = 100;
    ctx->volume_pct = volume_pct;
    /* ES8311 DAC volume reg 0x32: 0x00 (-95.5 dB) .. 0xBF (0 dB) */
    uint8_t reg_val = (uint8_t)(((uint32_t)volume_pct * 0xBFu) / 100u);
    return wr_reg(ctx, 0x32, reg_val);
}

esp_err_t p4_es8311_set_mute(p4_es8311_t *ctx, bool mute)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    return wr_reg(ctx, 0x31, mute ? 0x60 : 0x00);
}

esp_err_t p4_es8311_set_pa(p4_es8311_t *ctx, bool enable)
{
    if (!ctx) return ESP_ERR_INVALID_ARG;
    ctx->pa_enabled = enable;
    if (ctx->pa_gpio >= 0) {
        gpio_set_level((gpio_num_t)ctx->pa_gpio, enable ? 1 : 0);
    }
    return ESP_OK;
}
