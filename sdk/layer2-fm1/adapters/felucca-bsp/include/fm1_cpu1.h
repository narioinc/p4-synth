#pragma once
#include <stdint.h>

static struct { uint32_t bad; } fm1_c1_mb;
static uint8_t fm1_c1_on = 0;
static uint8_t fm1_c1_gave_up = 0;

static inline void fm1_cpu1_bar(void) { }
static inline void fm1_cpu1_hold(void) { }
static inline void fm1_cpu1_halt(void) { }
static inline int fm1_cpu1_start(void) { return 0; }
static inline int fm1_cpu1_run(void (*fn)(uint32_t), uint32_t arg) { if (fn) fn(arg); return 1; }
static inline int fm1_cpu1_wait(void) { return 0; }
