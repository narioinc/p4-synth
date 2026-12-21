#pragma once
#include <stdint.h>

#define FM1_CRASH_MAGIC 0x43525348u

typedef struct {
    uint32_t magic, count, flags, core;
    uint32_t pc, sp, msg, cause, vec, emu, dbg, rets;
    uint32_t r[16];
} fm1_crash_t;

static fm1_crash_t fm1_crash;

static inline uint32_t fm1_icfg(void) { return 0; }
static inline void fm1_icfg_set(uint32_t v) { (void)v; }
static inline void fm1_irq_off(void) { }
static inline void fm1_irq_on(void) { }
static inline void fm1_irq_init(void) { }
static inline void fm1_irq_attach(uint32_t n, void (*h)(void), uint32_t prio) { (void)n; (void)h; (void)prio; }
static inline void fm1_irq_mask(uint32_t n) { (void)n; }
static inline void fm1_irq_enable_all(void) { }
