#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_ble_rf.h */
#include <stdint.h>

static inline void fm1_ble_rf_init(const void *trims) { (void)trims; }
static inline void fm1_ble_rf_deinit(void) {}
