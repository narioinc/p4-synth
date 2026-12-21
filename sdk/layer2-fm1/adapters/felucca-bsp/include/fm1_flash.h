#pragma once
#include <stdint.h>
#include <string.h>
#include "fm1_flash_id.h"
#include "fm1_xip.h"
#include "p4synth_fm1/fm1_virt.h"

#ifndef RAMFN
#define RAMFN
#endif

static inline void *fl_far(void *p) { return p; }
#define FL_FAR(fn) (fn)
#define FL_XIP(off) FM1_XIP(off)
#define FL_DATA_LO 0x00097000u
#define FL_DATA_HI 0x000E0000u
#define FL_GLOB_LO 0x000FC000u
#define FL_GLOB_HI 0x000FF000u
#define FL_OTA_LO  0x000E0000u
#define FL_OTA_HI  0x000E5000u
#define FL_FM6_LO  0x000E5000u
#define FL_FM6_HI  0x000E7000u
#define FL_USR4_LO 0x000E7000u
#define FL_USR4_HI 0x000FB000u
#define FL_IN(off, n, lo, hi) ((uint32_t)(off) >= (lo) && (uint32_t)(off) <= (hi) && (uint32_t)(n) <= (hi) - (uint32_t)(off))
#define FL_STORE_OK(off, n) (FL_IN(off, n, FL_DATA_LO, FL_DATA_HI) || FL_IN(off, n, FL_GLOB_LO, FL_GLOB_HI) || FL_IN(off, n, FL_FM6_LO, FL_FM6_HI) || FL_IN(off, n, FL_USR4_LO, FL_USR4_HI))
#define FL_RANGE_OK(off, n) (FL_STORE_OK(off, n) || FL_IN(off, n, FL_OTA_LO, FL_OTA_HI))

static inline uint32_t irq_save(void) { return 0; }
static inline void irq_restore(uint32_t f) { (void)f; }
static inline uint32_t fl_jedec_ram(void) { return 0x856014u; }
static inline uint32_t fl_status_ram(void) { return 0; }
static inline int fl_read_ram(uint32_t off, uint8_t *dst, uint32_t n) { return fm1_virt_flash_read(off, dst, n); }
static inline int fl_erase4k_ram(uint32_t off, uint32_t *took_us) { if (took_us) *took_us = 10; return fm1_virt_flash_erase_sector(off); }
static inline int fl_prog_ram(uint32_t off, const uint8_t *src, uint32_t n, uint32_t *took_us) { if (took_us) *took_us = 10; return fm1_virt_flash_program(off, src, n); }
static inline void fl_plain_window_init(void) { }
static inline int fl_erase4k(uint32_t off, uint32_t *took_us) { return fl_erase4k_ram(off, took_us); }
static inline int fl_write(uint32_t off, const uint8_t *src_ram, uint32_t n) { return fl_prog_ram(off, src_ram, n, NULL); }
static inline int fl_verify_xip(uint32_t off, const uint8_t *ref, uint32_t n) { return memcmp(FL_XIP(off), ref, n) == 0 ? 0 : -1; }
