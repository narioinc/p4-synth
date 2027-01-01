#include "p4_util_es8388.h"
#include <string.h>

static esp_err_t wr_reg(p4_es8388_t *ctx, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = { reg, val };
    return i2c_master_transmit(ctx->dev, buf, sizeof(buf), 50);
}

esp_err_t p4_es8388_init(p4_es8388_t *ctx, i2c_master_bus_handle_t bus, uint8_t i2c_addr, uint32_t clk_hz)
{
    if (!ctx || !bus) return ESP_ERR_INVALID_ARG;
    memset(ctx, 0, sizeof(*ctx));
    ctx->addr = i2c_addr ? i2c_addr : P4_ES8388_ADDR_DEFAULT;

    i2c_device_config_t dcfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address  = ctx->addr,
        .scl_speed_hz    = clk_hz ? clk_hz : 400000,
    };
    esp_err_t err = i2c_master_bus_add_device(bus, &dcfg, &ctx->dev);
    if (err != ESP_OK) return err;

    /* Standard ES8388 stereo I2S slave 16-bit DAC + LOUT1/ROUT1/LOUT2/ROUT2 output init */
    static const uint8_t seq[][2] = {
        { 0x04, 0x00 }, /* DACPOWER: outputs off during setup */
        { 0x08, 0x00 }, /* MASTERMODE: I2S slave */
        { 0x02, 0xF3 }, /* CHIPPOWER: power down ADC/DAC */
        { 0x00, 0x06 }, /* CONTROL1: VMIDSEL=50k, EnRef */
        { 0x01, 0x58 }, /* CONTROL2: analog power up */
        { 0x17, 0x18 }, /* DACCONTROL1: 16-bit I2S */
        { 0x18, 0x02 }, /* DACCONTROL2: MCLK/256 */
        { 0x1A, 0x00 }, /* LDACVOL: 0 dB */
        { 0x1B, 0x00 }, /* RDACVOL: 0 dB */
        { 0x27, 0xB8 }, /* DACCONTROL17: LD2LO enable */
        { 0x2A, 0xB8 }, /* DACCONTROL20: RD2RO enable */
        { 0x02, 0x00 }, /* CHIPPOWER: power up */
        { 0x04, 0x3C }, /* DACPOWER: LOUT1/ROUT1/LOUT2/ROUT2 enabled */
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        err = wr_reg(ctx, seq[i][0], seq[i][1]);
        if (err != ESP_OK) return err;
    }
    return p4_es8388_set_volume(ctx, 80);
}

esp_err_t p4_es8388_deinit(p4_es8388_t *ctx)
{
    if (!ctx || !ctx->dev) return ESP_OK;
    wr_reg(ctx, 0x04, 0x00);
    esp_err_t err = i2c_master_bus_rm_device(ctx->dev);
    ctx->dev = NULL;
    return err;
}

esp_err_t p4_es8388_set_volume(p4_es8388_t *ctx, uint8_t volume_pct)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    if (volume_pct > 100) volume_pct = 100;
    ctx->volume_pct = volume_pct;
    /* LOUT1/ROUT1/LOUT2/ROUT2 analog gain: 0x00 (-45 dB) .. 0x21 (+4.5 dB) */
    uint8_t reg_val = (uint8_t)((volume_pct * 33u) / 100u);
    esp_err_t err = wr_reg(ctx, 0x2E, reg_val);
    if (err == ESP_OK) err = wr_reg(ctx, 0x2F, reg_val);
    if (err == ESP_OK) err = wr_reg(ctx, 0x30, reg_val);
    if (err == ESP_OK) err = wr_reg(ctx, 0x31, reg_val);
    return err;
}

esp_err_t p4_es8388_set_mute(p4_es8388_t *ctx, bool mute)
{
    if (!ctx || !ctx->dev) return ESP_ERR_INVALID_ARG;
    ctx->muted = mute;
    /* DACCONTROL3 bit 2 = DACMute */
    return wr_reg(ctx, 0x19, mute ? 0x04 : 0x00);
}
