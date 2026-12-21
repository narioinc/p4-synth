#pragma once
/*
 * P4-1 Synth Layer 2 Adapter: felucca-bsp (Pure-C99 boundary -> ESP-IDF runtime)
 * Zero ESP-IDF / FreeRTOS headers are included here so upstream bare-metal FM-1
 * firmwares (SLOOP 1/2, JIANT FM, Felucca, X0X, Melodee) never suffer macro collisions.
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

/* Pure-C99 OS/Timer/Audio/WDT bridge implemented in felucca_bsp_p4.c */
uint64_t felucca_p4_time_us(void);
void     felucca_p4_delay_us(uint32_t us);
void     felucca_p4_delay_ms(uint32_t ms);
void     felucca_p4_yield_ms(uint32_t ms);
void     felucca_p4_start_timer5(void (*isr)(void));
void     felucca_p4_start_audio_pump(int32_t *buf, uint32_t half_words, void (*isr)(void));
void     felucca_p4_stop_audio_pump(void);
uint32_t felucca_p4_audio_free_half(void);
void     felucca_p4_audio_ack_half(void);

#ifdef __cplusplus
}
#endif
