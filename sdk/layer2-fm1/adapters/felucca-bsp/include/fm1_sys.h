#pragma once
#include <stdint.h>
#include "felucca_bsp_p4.h"

static uint32_t fm1_p33_timeouts;
static struct {
    uint32_t p3_rst;
    uint32_t rst_src;
    uint32_t vdc14;
    uint32_t sysvdd;
    uint32_t wdt;
    uint8_t  wdt_con;
} fm1_boot = { 1, 1, 0, 0, 0, 0 };

static inline void     fm1_mailbox_clear(void) { }
static inline uint8_t  fm1_p33_read(uint32_t a) { (void)a; return 0; }
static inline void     fm1_p33_write(uint32_t a, uint8_t d) { (void)a; (void)d; }
static inline void     fm1_p33_or(uint32_t a, uint8_t d) { (void)a; (void)d; }
static inline void     fm1_p33_and(uint32_t a, uint8_t d) { (void)a; (void)d; }
static inline uint32_t fm1_vdc14(void) { return 7u; }
static inline uint32_t fm1_sysvdd(void) { return 15u; }
static inline void     fm1_supplies_stock(void) { }
static inline void     fm1_wdt_arm(uint8_t t) { (void)t; }
static inline void     fm1_wdt_feed(void) { felucca_p4_yield_ms(1); }
static inline void     fm1_wdt_stop(void) { }
static inline void     fm1_reset_reason(void) { }
static inline void     fm1_reboot(void) { }
static inline void     fm1_core_reset(void) { }
static inline void     fm1_enter_uboot(void) { }
static inline void     fm1_enter_update(const uint8_t *parm) { (void)parm; }
static inline void     fm1_updata_parm_clear(void) { }
static inline int      fm1_mem_readable(uint32_t a, uint32_t n) { (void)a; (void)n; return 1; }
static inline uint8_t  fm1_peek8(uint32_t a) { (void)a; return 0; }
static inline int      fm1_clk_320(void) { return 1; }
static inline uint32_t fm1_cnum(void) { return 0; }
static inline void     fm1_core1_stop(void) { }
