#pragma once
#include <stdint.h>

static inline int     fm1_led_anim_on(void) { return 0; }
static inline void    fm1_led_anim_start(int dim) { (void)dim; }
static inline void    fm1_led_anim_step(void) { }
static inline void    fm1_led_anim_stop(void) { }
static inline uint8_t fm1_anim_bright(uint32_t i) { (void)i; return 0; }
static inline uint8_t fm1_anim_level(uint32_t i) { (void)i; return 0; }
static inline uint8_t fm1_anim_q(uint32_t i) { (void)i; return 0; }
