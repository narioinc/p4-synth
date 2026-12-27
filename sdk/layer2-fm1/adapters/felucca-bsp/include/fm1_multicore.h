#pragma once
#include <stdint.h>
#include "fm1_time.h"

#define FM1_MC_BAR_MAGIC 0x3152414Au
#define FM1_MC_CLK_ARMED (1u << 16)
#define FM1_MC_CLK_TRIP  (2u << 16)

typedef struct {
    volatile uint32_t job, arg;
    void (*volatile fn)(uint32_t);
    volatile uint32_t check;
    volatile uint32_t alive, done, bad;
} fm1_mc_box_t;

typedef struct { uint32_t magic, barred; } fm1_mc_bar_t;

static fm1_mc_box_t fm1_mc_box;
static fm1_mc_bar_t fm1_mc_bar;
static uint8_t fm1_mc_on = 0;
static uint8_t fm1_mc_lost = 0;
static uint32_t fm1_mc_max_ticks = 0;

static inline uint32_t fm1_mc_ticks(void) { return fm1_ticks(); }
static inline int fm1_mc_barred(void) { return 0; }
static inline void fm1_mc_bar_set(void) { fm1_mc_bar.magic = FM1_MC_BAR_MAGIC; fm1_mc_bar.barred |= 1u; }
static inline void fm1_mc_hold(void) { fm1_mc_on = 0; }
static inline void fm1_mc_park(void) { }
static inline int fm1_mc_start(void) { fm1_mc_on = 0; return 0; }
static inline int fm1_multicore_start(void) { fm1_mc_on = 0; return 0; }
static inline int fm1_mc_run(void (*fn)(uint32_t), uint32_t arg) { (void)fn; (void)arg; return 0; }
static inline int fm1_mc_done(uint32_t j) { (void)j; return 1; }
static inline int fm1_mc_wait(void) { return 0; }

/* Single-core fallback stubs for Felucca/Tonitor audio_worker when FELUCCA_DUAL_CORE=0 */
#if defined(FELUCCA_DUAL_CORE) && (FELUCCA_DUAL_CORE == 0)
static int audio_worker_online = 0;
#define audio_worker_check(...)  ((void)0)
#define audio_worker_submit(...) (0)
#define audio_worker_join(...)   (0)
#endif
