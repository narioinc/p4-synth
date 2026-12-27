#pragma once
#include <stdint.h>

#define FM1_ADC_MASTER 0u
#define FM1_ADC_BATT   3u
#define FM1_ADC_CON(div, delay) ((uint32_t)((div) & 7u) | 8u | ((uint32_t)((delay) & 15u) << 12))
#define FM1_ADC_CON_SDK FM1_ADC_CON(6, 15)

static volatile struct {
    uint16_t con;
    uint16_t master;
    uint16_t batt;
    uint16_t vbat_mv;
    uint8_t  batt_n;
    uint16_t timeouts;
    uint16_t us;
    uint8_t  time_req;
    uint8_t  immediate;
    uint8_t  selftest;
    uint8_t  drive;
    uint8_t  probe;
    uint8_t  driven;
    uint8_t  probing;
    uint8_t  phase;
} fm1_an = { .master = 950u, .batt = 600u, .vbat_mv = 4100u };

static inline void fm1_adc_init(void) { }
static inline int32_t fm1_adc_read(uint32_t ch) { return (ch == FM1_ADC_BATT) ? 600 : 950; }
static inline int fl_id_ok(uint32_t id) { (void)id; return 1; }
