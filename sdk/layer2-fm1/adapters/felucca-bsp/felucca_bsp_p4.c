#include "felucca_bsp_p4.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_rom_sys.h"

/* ============================================================================
 * Virtual ST7789 SPI Stream Decoder
 * ============================================================================ */
static uint8_t  s_last_cmd = 0;
static uint16_t s_x0 = 0, s_x1 = 239, s_y0 = 0, s_y1 = 239;

void felucca_p4_lcd_cmd(uint8_t cmd)
{
    s_last_cmd = cmd;
}

void felucca_p4_lcd_data(const void *data, size_t len)
{
    const uint8_t *b = (const uint8_t *)data;
    if (!b || len == 0) return;

    if (s_last_cmd == 0x2A && len >= 4) { /* CASET */
        s_x0 = (uint16_t)((b[0] << 8) | b[1]);
        s_x1 = (uint16_t)((b[2] << 8) | b[3]);
    } else if (s_last_cmd == 0x2B && len >= 4) { /* RASET */
        s_y0 = (uint16_t)((b[0] << 8) | b[1]);
        s_y1 = (uint16_t)((b[2] << 8) | b[3]);
    } else if (s_last_cmd == 0x2C && len >= 2) { /* RAMWR */
        int w = (int)s_x1 - (int)s_x0 + 1;
        int h = (w > 0) ? (int)(len / ((size_t)w * 2U)) : 0;
        if (w > 0 && h > 0) {
            fm1_virt_lcd_blit_be(s_x0, s_y0, w, h, b);
            s_y0 = (uint16_t)(s_y0 + h);
        }
    }
}

/* ============================================================================
 * Pure-C99 OS / Timer / Core 1 Audio Pump Bridge
 * ============================================================================ */
uint64_t felucca_p4_time_us(void) { return (uint64_t)esp_timer_get_time(); }
void     felucca_p4_delay_us(uint32_t us) { esp_rom_delay_us(us); }
void     felucca_p4_delay_ms(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
void     felucca_p4_yield_ms(uint32_t ms) { vTaskDelay(ms ? pdMS_TO_TICKS(ms) : 1); }

static void (*s_t5_isr)(void) = NULL;
static void timer5_task(void *arg)
{
    (void)arg;
    while (1) {
        if (s_t5_isr) s_t5_isr();
        vTaskDelay(1);
    }
}

void felucca_p4_start_timer5(void (*isr)(void))
{
    s_t5_isr = isr;
    /* Priority 7 outranks fm1_app (prio 5) so fm1_ms always advances during busy-waits */
    xTaskCreatePinnedToCore(timer5_task, "fm1_t5", 4096, NULL, 7, NULL, 0);
}

static int32_t *s_abuf = NULL;
static uint32_t s_ahalf = 0;
static volatile uint32_t s_afill = 0;
static void (*s_audio_isr)(void) = NULL;

uint32_t felucca_p4_audio_free_half(void) { return s_afill; }

void felucca_p4_audio_ack_half(void)
{
    if (s_abuf && s_ahalf > 0) {
        fm1_virt_audio_submit_q23(s_abuf + s_afill * s_ahalf, s_ahalf / 2u);
        s_afill ^= 1u;
    }
}

static void audio_pump_task(void *arg)
{
    (void)arg;
    while (1) {
        if (s_abuf && s_ahalf > 0 && s_audio_isr && fm1_virt_audio_free_frames() >= (s_ahalf / 2u)) {
            uint32_t before = s_afill;
            s_audio_isr();
            if (s_afill == before) {
                vTaskDelay(1);
            }
        } else {
            vTaskDelay(1);
        }
    }
}

void felucca_p4_start_audio_pump(int32_t *buf, uint32_t half_words, void (*isr)(void))
{
    s_abuf = buf;
    s_ahalf = half_words;
    s_afill = 0;
    s_audio_isr = isr;
    /* Run on Core 1 so Core 0 stays free for UI + SDIO Web UI streaming */
    xTaskCreatePinnedToCore(audio_pump_task, "fm1_alnk", 8192, NULL, 12, NULL, 1);
}

void felucca_p4_stop_audio_pump(void)
{
    s_abuf = NULL;
}
