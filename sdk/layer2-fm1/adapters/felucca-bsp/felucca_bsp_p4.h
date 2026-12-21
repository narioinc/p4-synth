#pragma once
/*
 * P4-1 Synth Layer 2 Adapter: felucca-bsp (ST7789 SPI stream + Q23 audio + key matrix)
 * Drop-in virtual hardware adapter for Felucca, SLOOP v1/v2, X0X, Melodee, dxsloop.
 */
#include <stdint.h>
#include <stddef.h>
#include "p4synth_fm1/fm1_virt.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Virtual ST7789 SPI command/data stream decoder -> fm1_virt_lcd_blit_be() */
void felucca_p4_lcd_cmd(uint8_t cmd);
void felucca_p4_lcd_data(const void *data, size_t len);

#ifdef __cplusplus
}
#endif
