#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_probe.h */
#include <stdint.h>

static inline void fm1_probe_read(uint32_t *w)
{
    if (!w) return;
    w[0] = 0u;
    w[1] = 0u;
    w[2] = 0u;
    w[3] = 0u;
    w[4] = 0u;
}
