#include "p4synth/p4_display_sinks.h"
#include "p4synth/p4_display.h"

#include <stdlib.h>
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_log.h"

static const char *TAG = "p4_disp_sink";

typedef struct {
    esp_lcd_panel_handle_t panel;
    int offset_x;
    int offset_y;
    uint16_t panel_w;
    uint16_t panel_h;
} esp_lcd_sink_ctx_t;

static void esp_lcd_flush_rect(void *vctx, int x, int y, int w, int h, const uint16_t *rgb565)
{
    esp_lcd_sink_ctx_t *c = (esp_lcd_sink_ctx_t *)vctx;
    if (!c || !c->panel || w <= 0 || h <= 0) return;

    int x0 = c->offset_x + x;
    int y0 = c->offset_y + y;
    int x1 = x0 + w;
    int y1 = y0 + h;
    if (x0 < 0 || y0 < 0 || x1 > (int)c->panel_w || y1 > (int)c->panel_h) {
        return;
    }
    esp_lcd_panel_draw_bitmap(c->panel, x0, y0, x1, y1, rgb565);
}

esp_err_t p4_display_attach_esp_lcd_panel(const char *name,
                                          esp_lcd_panel_handle_t panel,
                                          uint16_t panel_w,
                                          uint16_t panel_h,
                                          int offset_x,
                                          int offset_y)
{
    if (!panel) return ESP_ERR_INVALID_ARG;

    esp_lcd_sink_ctx_t *ctx = (esp_lcd_sink_ctx_t *)calloc(1, sizeof(esp_lcd_sink_ctx_t));
    if (!ctx) return ESP_ERR_NO_MEM;
    ctx->panel = panel;
    ctx->panel_w = panel_w ? panel_w : p4_display_width();
    ctx->panel_h = panel_h ? panel_h : p4_display_height();
    ctx->offset_x = offset_x;
    ctx->offset_y = offset_y;

    p4_display_sink_t sink = {
        .name = name ? name : "esp_lcd",
        .width = ctx->panel_w,
        .height = ctx->panel_h,
        .ctx = ctx,
        .flush_rect = esp_lcd_flush_rect,
    };
    esp_err_t err = p4_display_register_sink(&sink);
    if (err != ESP_OK) {
        free(ctx);
        return err;
    }
    ESP_LOGI(TAG, "Attached physical esp_lcd sink '%s' (%ux%u, offset=%d,%d)",
             sink.name, sink.width, sink.height, offset_x, offset_y);
    return ESP_OK;
}

esp_err_t p4_display_attach_st7789(const p4_st7789_config_t *cfg)
{
    if (!cfg) return ESP_ERR_INVALID_ARG;

    uint16_t w = cfg->width ? cfg->width : 240;
    uint16_t h = cfg->height ? cfg->height : 240;
    uint32_t pclk = cfg->pclk_hz ? cfg->pclk_hz : (40 * 1000 * 1000);

    spi_bus_config_t buscfg = {
        .sclk_io_num = cfg->gpio_sclk,
        .mosi_io_num = cfg->gpio_mosi,
        .miso_io_num = -1,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = w * 40 * sizeof(uint16_t),
    };
    esp_err_t err = spi_bus_initialize((spi_host_device_t)cfg->spi_host, &buscfg, SPI_DMA_CH_AUTO);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
        return err;
    }

    esp_lcd_panel_io_handle_t io_handle = NULL;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num = cfg->gpio_dc,
        .cs_gpio_num = cfg->gpio_cs,
        .pclk_hz = pclk,
        .lcd_cmd_bits = 8,
        .lcd_param_bits = 8,
        .spi_mode = 0,
        .trans_queue_depth = 8,
    };
    err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)cfg->spi_host, &io_config, &io_handle);
    if (err != ESP_OK) return err;

    esp_lcd_panel_handle_t panel = NULL;
    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = cfg->gpio_rst,
        .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_RGB,
        .bits_per_pixel = 16,
    };
    err = esp_lcd_new_panel_st7789(io_handle, &panel_config, &panel);
    if (err != ESP_OK) return err;

    esp_lcd_panel_reset(panel);
    esp_lcd_panel_init(panel);
    esp_lcd_panel_invert_color(panel, cfg->invert_colors);
    esp_lcd_panel_swap_xy(panel, cfg->swap_xy);
    esp_lcd_panel_mirror(panel, cfg->mirror_x, cfg->mirror_y);
    esp_lcd_panel_disp_on_off(panel, true);

    if (cfg->gpio_bl >= 0) {
        gpio_config_t bl_cfg = {
            .pin_bit_mask = (1ULL << cfg->gpio_bl),
            .mode = GPIO_MODE_OUTPUT,
        };
        gpio_config(&bl_cfg);
        gpio_set_level((gpio_num_t)cfg->gpio_bl, 1);
    }

    return p4_display_attach_esp_lcd_panel("st7789_spi", panel, w, h, 0, 0);
}
