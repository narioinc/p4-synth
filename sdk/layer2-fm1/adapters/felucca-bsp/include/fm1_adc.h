#pragma once
#include <stdint.h>

#define FM1_ADC_MASTER 0u
#define FM1_ADC_BATT   3u

static inline void fm1_adc_init(void) { }
static inline int32_t fm1_adc_read(uint32_t ch) { return (ch == FM1_ADC_BATT) ? 600 : 950; }
