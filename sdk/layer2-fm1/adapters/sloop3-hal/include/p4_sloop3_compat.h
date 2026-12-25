#pragma once
/**
 * @file p4_sloop3_compat.h
 * @brief Layer 2 Adapter: SLOOP 3 / PC-Twin POSIX Clock & Audio Half-Buffer Compatibility Shim.
 */
#include <time.h>
#ifndef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_THREAD_CPUTIME_ID CLOCK_MONOTONIC
#endif
/** @brief Active audio half-buffer quiet/idle indicator shared with SLOOP 3 HAL. */
extern int tw_quiet_half;
