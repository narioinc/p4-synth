#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_debug.h */
#include <stdint.h>
#include "fm1_time.h"
#include "fm1_perf.h"

static inline int fm1_dbg_ok(uint32_t addr, uint32_t words)
{
    (void)addr; (void)words;
    return 0;
}

static inline uint32_t fm1_dbg_rd(uint32_t addr)
{
    (void)addr;
    return 0u;
}

static inline void fm1_dbg_wr(uint32_t addr, uint32_t v)
{
    (void)addr; (void)v;
}

static inline uint32_t fm1_dbg_clock(uint32_t it, uint32_t *c0, uint32_t *c1)
{
    uint32_t t0 = fm1_time_us();
    uint32_t cyc0 = fm1_perf_cycles();
    for (volatile uint32_t i = 0; i < it; i++) {}
    uint32_t cyc1 = fm1_perf_cycles();
    uint32_t t1 = fm1_time_us();
    if (c0) *c0 = cyc0;
    if (c1) *c1 = cyc1;
    return (t1 - t0) * 24u;
}
