#pragma once
#include <stdint.h>
#include "fm1_clk320.h"

#define FM1_CLK320_OK       0
#define FM1_CLK320_EALREADY 1
#define FM1_CLK320_EVERIFY  9
#define FM1_CLK320_MULT_320 240u

static inline uint32_t fm1_clk_mhz(void) { return 400u; }
static inline uint32_t fm1_sfc_baud(void) { return 1u; }
static inline int fm1_clk320_go(uint32_t *t)
{
    if (t) { t[0] = 100u; t[1] = 100u; }
    return FM1_CLK320_EALREADY;
}
