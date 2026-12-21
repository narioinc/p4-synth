#pragma once
#include <stdint.h>

#define FM1_GUARD_STACK 1u
#define FM1_GUARD_WRITE 2u
#define FM1_GUARD_BUS   4u
#define FM1_GUARD_PC    8u

static char _guard0[4], _ustack_lo[4], _ustack_top[4], _guard1[4], _sstack_lo[4], _sstack_top[4], _etext[4];
static uint32_t _low_start[1], _low_end[1], _hot_load[1], _hot_start[1], _hot_end[1];

static inline void fm1_guard_enable(uint32_t which) { (void)which; }
static inline void fm1_guard_pc_open(void) { }
static inline void fm1_guard_lock_top(void) { }
static inline void fm1_guard_unlock_top(void) { }
static inline int fm1_guard_top_locked(void) { return 0; }
static inline uint32_t fm1_sp(void) { uint32_t x = 0; return (uint32_t)(uintptr_t)&x; }
static inline uint32_t fm1_ssp(void) { return fm1_sp(); }
static inline uint32_t fm1_usp(void) { return fm1_sp(); }
