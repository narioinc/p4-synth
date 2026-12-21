#pragma once
#include <stdint.h>
#include "felucca_bsp_p4.h"

#define FM1_TICKS_PER_US 24u

static inline void     fm1_time_init(void) { }
static inline uint32_t fm1_ticks(void) { return (uint32_t)(felucca_p4_time_us() * FM1_TICKS_PER_US); }
static inline uint32_t fm1_micros(void) { return (uint32_t)felucca_p4_time_us(); }
static inline void     fm1_delay_us(uint32_t us) { felucca_p4_delay_us(us); }
static inline void     fm1_delay_ms(uint32_t ms) { felucca_p4_delay_ms(ms); }
