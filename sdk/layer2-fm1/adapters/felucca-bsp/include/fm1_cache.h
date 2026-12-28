#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_cache.h (ESP32-P4 has 32 MB PSRAM) */
#include <stdint.h>
#include <stddef.h>
#include "fm1_cc.h"

enum {
    FM1_CACHE_DISABLED,
    FM1_CACHE_READY,
    FM1_CACHE_RETRY,
    FM1_CACHE_EXTERNAL_MEMORY,
    FM1_CACHE_TIMEOUT,
    FM1_CACHE_WAY_FAILED,
    FM1_CACHE_MEMORY_FAILED
};

static struct {
    uint32_t status, con_before, data_before, instruction_before;
    uint32_t con_after, data_after, instruction_after, failure_address, test_ticks;
} fm1_cache;

static inline void fm1_cache_init(void) { fm1_cache.status = FM1_CACHE_DISABLED; }
static inline int  fm1_cache_ready(void) { return 0; }
static inline void *fm1_cache_ram_base(void) { return NULL; }
static inline uint32_t fm1_cache_ram_size(void) { return 0u; }
