#pragma once
#include <stdint.h>

/* Portable P4 Layer 2 stub for Felucca/Dinghy hardware cycle/stall counters (fm1_perf.h) */
static inline uint32_t fm1_perf_cycles(void) { return 0u; }
static inline int      fm1_perf_cycles_run(void) { return 0; }
static inline void     fm1_perf_stalls(uint32_t s[3])
{
    if (s) {
        s[0] = 0u;
        s[1] = 0u;
        s[2] = 0u;
    }
}
static inline void     fm1_perf_stalls_enable(int on) { (void)on; }
