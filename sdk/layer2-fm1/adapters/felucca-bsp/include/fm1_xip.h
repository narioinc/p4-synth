#pragma once
#include <stdint.h>
#include "p4synth_fm1/fm1_virt.h"

#define FM1_XIP(off) ((const uint8_t *)(fm1_virt_flash_base() + (uint32_t)(off)))
static inline const uint8_t *fm1_xip_ptr(uint32_t off) { return FM1_XIP(off); }
