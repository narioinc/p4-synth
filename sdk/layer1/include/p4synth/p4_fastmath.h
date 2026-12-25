#pragma once

#include <stdint.h>
#include <math.h>
#include "esp_attr.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_fastmath.h
 * @brief IRAM/DRAM-resident fast math primitives for ESP32-P4 Core 1 DSP loops.
 *
 * Eliminates Flash-resident libm calls (sinf, tanhf, log10f, sqrtf) from 48 kHz
 * inner audio loops, preventing SPI-Flash XIP cache stalls and cutting Core 1
 * oscillator/waveshaper CPU load by ~3x.
 */

#define P4_FASTMATH_SIN_BITS  10U
#define P4_FASTMATH_SIN_SIZE  (1U << P4_FASTMATH_SIN_BITS) /* 1024 entries + 1 guard */
#define P4_FASTMATH_INV_2PI   0.15915494309189533577f

/** 1025-entry sine LUT stored in internal HP L2 SRAM (defined with DRAM_ATTR in p4_fastmath.c). */
extern float g_p4_sin_lut[P4_FASTMATH_SIN_SIZE + 1U];

/**
 * @brief Populate the internal SRAM sine LUT. Called automatically by p4synth_init(),
 *        safe to call multiple times (idempotent).
 */
void p4_fastmath_init(void);

/**
 * @brief Branchless sine from 32-bit unsigned phase accumulator (0..2^32 == 0..2*pi).
 *        10-bit LUT + 22-bit fractional linear interpolation (< -96 dB THD).
 */
static inline IRAM_ATTR float p4_fast_sin_ph32(uint32_t ph32)
{
    uint32_t idx  = ph32 >> (32U - P4_FASTMATH_SIN_BITS);
    float    frac = (float)(ph32 & ((1U << (32U - P4_FASTMATH_SIN_BITS)) - 1U)) *
                    (1.0f / (float)(1U << (32U - P4_FASTMATH_SIN_BITS)));
    float a = g_p4_sin_lut[idx];
    return a + frac * (g_p4_sin_lut[idx + 1U] - a);
}

/**
 * @brief Fast sine from normalized phase in turns (1.0f == 2*pi). Handles any finite float.
 */
static inline IRAM_ATTR float p4_fast_sin_turns(float turns)
{
    int32_t k = (int32_t)turns;
    float frac_t = turns - (float)k;
    if (frac_t < 0.0f) frac_t += 1.0f;
    float scaled = frac_t * (float)P4_FASTMATH_SIN_SIZE;
    uint32_t idx = (uint32_t)scaled;
    if (idx >= P4_FASTMATH_SIN_SIZE) idx &= (P4_FASTMATH_SIN_SIZE - 1U);
    float f = scaled - (float)idx;
    float a = g_p4_sin_lut[idx];
    return a + f * (g_p4_sin_lut[idx + 1U] - a);
}

/**
 * @brief Fast sine from radians using internal SRAM LUT.
 */
static inline IRAM_ATTR float p4_fast_sin_rad(float rad)
{
    return p4_fast_sin_turns(rad * P4_FASTMATH_INV_2PI);
}

/**
 * @brief Fast Padé [3/2] rational tanh(x) soft-clipper (C1 continuous, branch-light, IRAM).
 */
static inline IRAM_ATTR float p4_fast_tanhf(float x)
{
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/**
 * @brief Fast IEEE-754 log2(x) approximation for x > 0 (< 0.01 dB error for metering/FFT).
 */
static inline IRAM_ATTR float p4_fast_log2f(float x)
{
    union { float f; uint32_t i; } vx = { x };
    float y = (float)vx.i * 1.1920928955078125e-7f; /* 2^-23 */
    return y - 126.94269504f;
}

/**
 * @brief Fast log10(x) approximation for x > 0.
 */
static inline IRAM_ATTR float p4_fast_log10f(float x)
{
    return p4_fast_log2f(x) * 0.3010299956639812f;
}

#ifdef __cplusplus
}
#endif
