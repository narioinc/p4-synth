#pragma once
#include <stdint.h>
#include "fm1_cpu1.h"

static inline int  fm1_core1_barred(void) { return 0; }
static inline void fm1_core1_bar_set(void) { }
static inline void fm1_core1_bar_clear(void) { }
#define fm1_core1_boot_allowed(...) (0)
