#pragma once
#include <stdint.h>

#define FM1_CPU1_MISREAD      1u
#define FM1_CPU1_USTACK_BYTES 2048u

static struct { uint32_t bad, jobs, rejected; } fm1_c1_mb;
static struct { uint32_t bad, jobs, rejected; } fm1_cpu1_mb;
static struct { uint32_t count; } fm1_cpu1_fault;
static uint8_t  fm1_c1_on = 0;
static uint8_t  fm1_c1_gave_up = 0;
static uint8_t  fm1_cpu1_on = 0;
static uint8_t  fm1_cpu1_gave_up = 0;
static uint32_t fm1_cpu1_t_run = 0;

static inline void fm1_cpu1_bar(void) { }
static inline void fm1_cpu1_bar_build(uint32_t id) { (void)id; }
static inline void fm1_cpu1_hold(void) { }
static inline void fm1_cpu1_halt(void) { }
static inline void fm1_cpu1_stop(void) { }
static inline void fm1_cpu1_sync(void) { }
static inline void fm1_cpu1_retire(uint32_t why) { (void)why; }
static inline int  fm1_cpu1_start(void) { return 0; }
static inline int  fm1_cpu1_flash_ok(void) { return 1; }
static inline int  fm1_cpu1_busy(void) { return 0; }
static inline int  fm1_cpu1_outstanding(void) { return 0; }
static inline int  fm1_cpu1_check(void) { return 0; }
static inline uint32_t fm1_cpu1_stack_used(void) { return 0; }
static inline int  fm1_cpu1_run(void (*fn)(uint32_t), uint32_t arg) { if (fn) fn(arg); return 1; }
static inline int  fm1_cpu1_run_x(void (*fn)(uint32_t), uint32_t arg, uint32_t tag) { (void)tag; if (fn) fn(arg); return 1; }
static inline int  fm1_cpu1_wait(void) { return 0; }
