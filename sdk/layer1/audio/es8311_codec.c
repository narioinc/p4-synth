#include "es8311_codec.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "p4_es8311";

/* ES8311 Register Map */
#define ES8311_REG_RESET        0x00
#define ES8311_REG_CLK_MGR1     0x01
#define ES8311_REG_CLK_MGR2     0x02
#define ES8311_REG_CLK_MGR3     0x03
#define ES8311_REG_CLK_MGR4     0x04
#define ES8311_REG_CLK_MGR5     0x05
#define ES8311_REG_CLK_MGR6     0x06
#define ES8311_REG_CLK_MGR7     0x07
#define ES8311_REG_CLK_MGR8     0x08
#define ES8311_REG_SDPIN        0x09
#define ES8311_REG_SDPOUT       0x0A
#define ES8311_REG_SYSTEM0B     0x0B
#define ES8311_REG_SYSTEM0C     0x0C
#define ES8311_REG_SYSTEM0D     0x0D
#define ES8311_REG_SYSTEM0E     0x0E
#define ES8311_REG_SYSTEM10     0x10
#define ES8311_REG_SYSTEM11     0x11
#define ES8311_REG_SYSTEM12     0x12
#define ES8311_REG_SYSTEM13     0x13
#define ES8311_REG_SYSTEM14     0x14
#define ES8311_REG_ADC17        0x17
#define ES8311_REG_DAC31        0x31
#define ES8311_REG_DAC32        0x32
#define ES8311_REG_DAC37        0x37
#define ES8311_REG_GPIO44       0x44
#define ES8311_REG_GP45         0x45
#define ES8311_REG_CHD1         0xFD
#define ES8311_REG_CHD2         0xFE

static i2c_master_bus_handle_t s_i2c_bus = NULL;
static i2c_master_dev_handle_t s_i2c_dev = NULL;
static int s_pa_gpio = -1;

i2c_master_bus_handle_t p4_board_get_i2c_bus(void)
{
    if (!s_i2c_bus) {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = 7, /* P4SYNTH_BOARD_I2C_SDA_GPIO */
            .scl_io_num = 8, /* P4SYNTH_BOARD_I2C_SCL_GPIO */
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        if (i2c_new_master_bus(&bus_cfg, &s_i2c_bus) != ESP_OK) {
            s_i2c_bus = NULL;
        }
    }
    return s_i2c_bus;
}

static esp_err_t es8311_write(uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(s_i2c_dev, buf, sizeof(buf), 100);
}

static esp_err_t es8311_read(uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(s_i2c_dev, &reg, 1, val, 1, 100);
}

esp_err_t p4_es8311_set_speaker_pa(bool enable)
{
    if (s_pa_gpio < 0) {
        return ESP_OK;
    }
    return gpio_set_level((gpio_num_t)s_pa_gpio, enable ? 1 : 0);
}

esp_err_t p4_es8311_set_volume(uint8_t volume_pct)
{
    if (!s_i2c_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (volume_pct > 100) {
        volume_pct = 100;
    }
    /* Map 0..100% to ES8311 DAC volume 0x00..0xBF (0xBF = 0 dBFS, full clean line/HP level). */
    uint8_t reg_val = (volume_pct == 0) ? 0x00 : (uint8_t)(0x7F + ((uint32_t)volume_pct * (0xBF - 0x7F)) / 100U);
    return es8311_write(ES8311_REG_DAC32, reg_val);
}

esp_err_t p4_es8311_set_adc_gain(uint8_t mic_gain_db, uint8_t digital_vol_pct)
{
    if (!s_i2c_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    if (mic_gain_db > 42) mic_gain_db = 42;
    if (digital_vol_pct > 100) digital_vol_pct = 100;
    uint8_t pga_step = (uint8_t)(mic_gain_db / 6U); /* 0..7 => 0..42 dB */
    esp_err_t err = es8311_write(ES8311_REG_SYSTEM14, (uint8_t)(0x10U | (pga_step & 0x07U)));
    if (err != ESP_OK) return err;
    uint8_t adc_vol = (digital_vol_pct == 0)
        ? 0x00
        : (uint8_t)(0x7F + ((uint32_t)digital_vol_pct * (0xBF - 0x7F)) / 100U);
    return es8311_write(ES8311_REG_ADC17, adc_vol);
}

esp_err_t p4_es8311_set_mute(bool mute)
{
    if (!s_i2c_dev) {
        return ESP_ERR_INVALID_STATE;
    }
    /* Bits 6 & 5 mute DAC soft/hard in REG_DAC31 */
    return es8311_write(ES8311_REG_DAC31, mute ? 0x60 : 0x00);
}

esp_err_t p4_es8311_init(const p4_es8311_config_t *cfg)
{
    if (!cfg) {
        return ESP_ERR_INVALID_ARG;
    }

    s_pa_gpio = cfg->pa_ctrl_gpio;
    if (s_pa_gpio >= 0) {
        gpio_config_t io_conf = {
            .pin_bit_mask = (1ULL << s_pa_gpio),
            .mode = GPIO_MODE_OUTPUT,
            .pull_up_en = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type = GPIO_INTR_DISABLE,
        };
        ESP_ERROR_CHECK(gpio_config(&io_conf));
        gpio_set_level((gpio_num_t)s_pa_gpio, 0); /* Keep speaker PA off during init */
    }

    if (!s_i2c_bus) {
        i2c_master_bus_config_t bus_cfg = {
            .i2c_port = I2C_NUM_0,
            .sda_io_num = cfg->i2c_sda_gpio,
            .scl_io_num = cfg->i2c_scl_gpio,
            .clk_source = I2C_CLK_SRC_DEFAULT,
            .glitch_ignore_cnt = 7,
            .flags.enable_internal_pullup = true,
        };
        ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_i2c_bus));
    }

    if (!s_i2c_dev) {
        i2c_device_config_t dev_cfg = {
            .dev_addr_length = I2C_ADDR_BIT_LEN_7,
            .device_address = cfg->i2c_addr,
            .scl_speed_hz = 400000,
        };
        ESP_ERROR_CHECK(i2c_master_bus_add_device(s_i2c_bus, &dev_cfg, &s_i2c_dev));
    }

    uint8_t id1 = 0, id2 = 0;
    esp_err_t err = es8311_read(ES8311_REG_CHD1, &id1);
    if (err == ESP_OK) {
        err = es8311_read(ES8311_REG_CHD2, &id2);
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "ES8311 I2C probe failed at 0x%02X (SDA=%d SCL=%d): %s",
                 cfg->i2c_addr, cfg->i2c_sda_gpio, cfg->i2c_scl_gpio, esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Detected ES8311 codec at 0x%02X (Chip ID: 0x%02X 0x%02X)", cfg->i2c_addr, id1, id2);

    /* Reset & wake ES8311 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_GPIO44, 0x08)); /* Enhance I2C noise immunity */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_GPIO44, 0x08));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR1, 0x30));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR2, 0x00));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR3, 0x10));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR4, 0x10));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR5, 0x00));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM0B, 0x00));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM0C, 0x00));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM10, 0x1F));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM11, 0x7F));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_RESET, 0x80)); /* CSM_ON, slave mode */

    /* Clock tree: MCLK = 256 * Fs (works identically for 44.1 kHz and 48 kHz!) */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR1, 0x3F)); /* MCLK from pin, all clocks on */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR2, 0x00)); /* pre_div=1, pre_multi=1 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR3, 0x10)); /* fs_mode=0, adc_osr=0x10 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR4, 0x10)); /* dac_osr=0x10 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR5, 0x00)); /* adc_div=1, dac_div=1 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR6, 0x03)); /* bclk_div=4 (64*Fs) */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR7, 0x00)); /* lrck_div_h=0 */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_CLK_MGR8, 0xFF)); /* lrck_div_l=255 (256*Fs) */

    /* I2S Standard 32-bit word length (SDP_WL = 0b100 -> 32-bit, fmt = 0b00 -> I2S) */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SDPIN, 0x10));
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SDPOUT, 0x10));

    /* Power up DAC & headphone driver; optionally power up ES8311 ADC + MIC/Line-In PGA */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM0D, 0x01)); /* Power up analog / VREF */
    if (cfg->enable_adc) {
        uint8_t gain_db = cfg->mic_gain_db ? cfg->mic_gain_db : 18;
        if (gain_db > 42) gain_db = 42;
        uint8_t pga_step = (uint8_t)(gain_db / 6U);
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM0E, 0x02)); /* Power UP ADC & PGA + DAC bias */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM12, 0x00)); /* Enable DAC */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM13, 0x10)); /* Enable HP output drive */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM14, (uint8_t)(0x10U | (pga_step & 0x07U))));
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_ADC17, 0xBF));    /* 0 dB ADC digital volume */
    } else {
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM0E, 0x62)); /* Power DOWN ADC & PGA (bits 6,5 = 1) */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM12, 0x00)); /* Enable DAC */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM13, 0x10)); /* Enable HP output drive */
        ESP_ERROR_CHECK(es8311_write(ES8311_REG_SYSTEM14, 0x00)); /* Mute/min MIC PGA gain */
    }
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_DAC37, 0x48));    /* Enable smooth DAC soft-ramp (no pops) */
    ESP_ERROR_CHECK(es8311_write(ES8311_REG_GP45, 0x00));

    vTaskDelay(pdMS_TO_TICKS(20));

    /* Keep muted & PA off here if caller pre-loads silence; caller unmutes cleanly after DMA primes */
    ESP_ERROR_CHECK(p4_es8311_set_volume(cfg->volume_pct));
    ESP_ERROR_CHECK(p4_es8311_set_mute(false));
    ESP_ERROR_CHECK(p4_es8311_set_speaker_pa(cfg->enable_speaker_pa));

    ESP_LOGI(TAG, "ES8311 ready (sr=%lu Hz, 32-bit I2S, vol=%u%%, speaker_pa=%d)",
             (unsigned long)cfg->sample_rate, (unsigned)cfg->volume_pct, (int)cfg->enable_speaker_pa);
    return ESP_OK;
}
