#include "felucca_bsp_p4.h"

static uint8_t s_last_cmd = 0;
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
