#pragma once
/**
 * @file felucca_bsp_p4.h
 * @brief Layer 2 Adapter: felucca-bsp (Pure-C99 Boundary -> ESP-IDF Runtime).
 *
 * Isolates upstream bare-metal FM-1 firmwares (SLOOP 1/2, JIANT FM, Felucca,
 * X0X, Melodee) from ESP-IDF / FreeRTOS macros while bridging ST7789 SPI LCD,
 * microsecond timers, Timer5 tick ISR, and double-buffered DMA audio pumping.
 */
#include <stdint.h>
#include <stddef.h>
#include "p4synth_fm1/fm1_virt.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Feed one ST7789 SPI command byte (e.g. CASET/RASET/RAMWR) into the virtual LCD decoder. */
void felucca_p4_lcd_cmd(uint8_t cmd);
/** @brief Feed ST7789 SPI data payload bytes (coordinates or RGB565-BE pixels) into the virtual LCD. */
void felucca_p4_lcd_data(const void *data, size_t len);

/** @brief Return monotonic system uptime in microseconds. */
uint64_t felucca_p4_time_us(void);
/** @brief Busy-wait for us microseconds (short hardware timing emulation). */
void     felucca_p4_delay_us(uint32_t us);
/** @brief Sleep/yield for ms milliseconds without starving ESP-IDF watchdog. */
void     felucca_p4_delay_ms(uint32_t ms);
/** @brief Cooperative yield for ms milliseconds from bare-metal main loops. */
void     felucca_p4_yield_ms(uint32_t ms);
/** @brief Start emulated FM-1 Timer5 periodic control ISR callback. */
void     felucca_p4_start_timer5(void (*isr)(void));
/** @brief Start double-buffered audio DMA pump invoking isr() every half_words int32 samples. */
void     felucca_p4_start_audio_pump(int32_t *buf, uint32_t half_words, void (*isr)(void));
/** @brief Stop the emulated audio DMA pump task cleanly. */
void     felucca_p4_stop_audio_pump(void);
/** @brief Return which DMA half-buffer (0 or 1) is currently ready to fill. */
uint32_t felucca_p4_audio_free_half(void);
/** @brief Acknowledge completion of the current DMA half-buffer fill. */
void     felucca_p4_audio_ack_half(void);

#ifdef __cplusplus
}
#endif
