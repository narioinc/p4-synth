#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_core1.h (single-core inline fallback) */
#include <stdint.h>

static inline void fm1_core1_boot(void) {}
static inline int  fm1_core1_submit(void (*fn)(void *), void *p) { (void)fn; (void)p; return 0; }
static inline int  fm1_core1_join(void) { return 1; }
static inline void fm1_core1_check(void) {}
static inline int  fm1_core1_online(void) { return 0; }
static inline void fm1_core1_retire(void) {}
