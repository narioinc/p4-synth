#pragma once
#include <stdint.h>

typedef struct {
    uint32_t pll2_con1, sys_div, sfc_baud, sfc_con, cache_b9;
} fm1_clk320_t;

static inline uint32_t fm1_clk320_mult(void) { return 240u; }
static inline int fm1_clk320_check(fm1_clk320_t *p) { (void)p; return 1; }
static inline void fm1_clk320_switch(const fm1_clk320_t *p) { (void)p; }
