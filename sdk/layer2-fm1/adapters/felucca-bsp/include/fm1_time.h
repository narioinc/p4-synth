#pragma once
#include <stdint.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define FM1_TICKS_PER_US 24u

static inline void fm1_time_init(void) { }
static inline uint32_t fm1_ticks(void) { return (uint32_t)((uint64_t)esp_timer_get_time() * FM1_TICKS_PER_US); }
static inline uint32_t fm1_micros(void) { return (uint32_t)esp_timer_get_time(); }
static inline void fm1_delay_us(uint32_t us) { esp_rom_delay_us(us); }
static inline void fm1_delay_ms(uint32_t ms) { vTaskDelay(pdMS_TO_TICKS(ms)); }
#ifdef HZ
#undef HZ
#endif
