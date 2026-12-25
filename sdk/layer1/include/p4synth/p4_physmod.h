#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_physmod.h
 * @brief Physical Modeling Synthesis: Karplus-Strong Plucked String & 16-Mode Modal Bank.
 *
 * Real-time acoustic waveguide and parallel modal resonator primitives for
 * plucked strings (guitar, harp, koto) and struck idiophones (marimba, bell, plate).
 */

/* ============================================================================
 * 1. Karplus-Strong Plucked String Waveguide (Guitar / Harp / Koto)
 * ============================================================================ */
#define P4_KS_MAX_LEN 1024 /* Supports down to ~47 Hz @ 48 kHz */

typedef struct {
    float sr;
    float buf[P4_KS_MAX_LEN];
    uint32_t len;
    uint32_t idx;
    float lp_prev;
    float damping;    /* 0.96 .. 0.9995 (decay time) */
    float brightness; /* 0.1 .. 0.95 (lowpass blend in loop) */
    uint32_t rng;
} p4_karplus_t;

/** @brief Initialize Karplus-Strong delay line at sample_rate Hz. */
void  p4_ks_init(p4_karplus_t *ks, float sample_rate);
/** @brief Excite string at freq_hz with velocity [0..1], brightness [0.1..0.95], and damping [0.96..0.9995]. */
void  p4_ks_pluck(p4_karplus_t *ks, float freq_hz, float velocity, float brightness, float damping);
/** @brief Advance waveguide by one sample and return string output. */
float p4_ks_process(p4_karplus_t *ks);

/* ============================================================================
 * 2. 16-Mode Parallel Modal Resonator Bank (Marimba / Bell / Plate / Glass)
 * ============================================================================ */
#define P4_MODAL_MODES 16

typedef struct {
    float sr;
    float y1[P4_MODAL_MODES];
    float y2[P4_MODAL_MODES];
    float a1[P4_MODAL_MODES];
    float a2[P4_MODAL_MODES];
    float gain[P4_MODAL_MODES];
} p4_modal_bank_t;

/** @brief Reset all 16 parallel 2-pole modal resonators for sample_rate Hz. */
void  p4_modal_init(p4_modal_bank_t *m, float sample_rate);
/** @brief Tune modal bank around base_freq_hz with structure [0..1], brightness [0..1], and damping [0..1]. */
void  p4_modal_tune(p4_modal_bank_t *m, float base_freq_hz, float structure, float brightness, float damping);
/** @brief Excite modal bank with one impulse/noise sample and return summed resonator output. */
float p4_modal_process(p4_modal_bank_t *m, float exciter);

#ifdef __cplusplus
}
#endif
