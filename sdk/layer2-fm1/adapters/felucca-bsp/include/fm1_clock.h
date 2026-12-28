#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_clock.h */
#include <stdint.h>

static inline void fm1_clock_regs(uint32_t r[3])
{
    if (!r) return;
    r[0] = 6u;          /* PLL1 source */
    r[1] = 0x0940022Bu; /* Nominal 360 MHz PLL1_0 */
    r[2] = 0x0750310Cu; /* Nominal 360 MHz PLL1_1 */
}
