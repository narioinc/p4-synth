#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_ble.h (BLE baseband stub on P4) */
#include <stdint.h>
#include "esp_random.h"
#include "fm1_cc.h"
#include "fm1_irq.h"
#include "fm1_time.h"
#include "fm1_ble_rf.h"

static inline void fm1_ble_bb_init(uint32_t base, uint32_t size) { (void)base; (void)size; }
static inline void fm1_ble_bb_deinit(void) {}
static inline void fm1_ble_col_wr(uint32_t link, uint32_t col, uint32_t val) { (void)link; (void)col; (void)val; }
static inline uint32_t fm1_ble_col_rd(uint32_t link, uint32_t col) { (void)link; (void)col; return 0u; }
static inline void fm1_ble_irq_attach(uint32_t prio) { (void)prio; }
static inline uint32_t fm1_ble_rng32(void) { return esp_random(); }
