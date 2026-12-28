#pragma once
/* P4-1 Synth Layer 2 shim for JieLi AC79 fm1_ctx.h (BLE cooperative context stub) */
#include <stdint.h>

static inline void fm1_ctx_switch(uint32_t *save_sp, uint32_t to_sp) { (void)save_sp; (void)to_sp; }
static inline void fm1_ctx_start(uint32_t *save_sp, uint32_t stack_top, void (*entry)(void *), void *arg)
{
    (void)save_sp; (void)stack_top; (void)entry; (void)arg;
}
