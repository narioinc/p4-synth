#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_ble_hal.h (BLE disabled on P4) */
#include <stdint.h>

#ifndef BLE_CONSOLE
#define BLE_CONSOLE 0
#endif

static inline void fm1_guard_stack_window(uint32_t lo, uint32_t hi) { (void)lo; (void)hi; }
static inline void fm1_irq_unmask(uint32_t n) { (void)n; }
static inline int  fm1_irq_is_masked(uint32_t n) { (void)n; return 1; }
static inline uint32_t fm1_clk_hz(int which) { (void)which; return 400000000u; }
static inline uint32_t fm1_irq_off_save(void) { return 0u; }
static inline void fm1_irq_restore(uint32_t s) { (void)s; }
