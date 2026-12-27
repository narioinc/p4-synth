#pragma once
#include <stdint.h>

/* Portable P4 Layer 2 stub for Felucca/Dinghy power rail & shutdown helpers (fm1_power.h) */
static int fm1_power_ready = 1;

static inline int  fm1_power_init(void) { return 1; }
static inline void fm1_power_off(void) { }
static inline void fm1_power_sleep(void) { }
static inline int  fm1_power_btn_held(void) { return 0; }
static inline int  fm1_power_usb_present(void) { return 1; }
static inline void fm1_vdc14_raise(void) { }
static inline void fm1_sysvdd_raise(void) { }
