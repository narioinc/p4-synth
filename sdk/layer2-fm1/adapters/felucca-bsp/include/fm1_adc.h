#pragma once
#include <stdint.h>

#define FM1_ADC_MASTER 0u
#define FM1_ADC_BATT   3u
#define FM1_ADC_CON(x) ((void)(x), 0u)

static volatile struct {
    uint16_t master;
    uint16_t batt;
    uint16_t vbat_mv;
} fm1_an = { 950u, 600u, 4100u };

static inline void fm1_adc_init(void) { }
static inline int32_t fm1_adc_read(uint32_t ch) { return (ch == FM1_ADC_BATT) ? 600 : 950; }
static inline int fl_id_ok(uint32_t id) { (void)id; return 1; }
