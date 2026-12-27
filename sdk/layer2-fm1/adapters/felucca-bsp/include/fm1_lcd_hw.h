#pragma once
#include <stdint.h>
#include <stddef.h>
#include "felucca_bsp_p4.h"

static uint32_t fm1_lcd_timeouts;

static inline void fm1_lcd_hw_init(void) { fm1_virt_lcd_fill(0, 0, 240, 240, 0); fm1_virt_lcd_flush(); }
static inline void fm1_lcd_baud(uint32_t div) { (void)div; }
static inline void fm1_lcd_send_cmd(uint8_t c) { felucca_p4_lcd_cmd(c); }
static inline void fm1_lcd_send_data(const void *p, uint32_t n) { felucca_p4_lcd_data(p, (size_t)n); }
static inline void fm1_lcd_wait(void) { }
static inline int  fm1_lcd_done(void) { return 1; }
static inline void fm1_lcd_deselect(void) { }
static inline void fm1_lcd_backlight(int on) { (void)on; }
static inline void fm1_padled_send(const void *p, uint32_t n) { (void)p; (void)n; }
static inline int  fm1_padled_done(void) { return 1; }
