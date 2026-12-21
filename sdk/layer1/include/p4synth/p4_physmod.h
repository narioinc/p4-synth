#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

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

void  p4_ks_init(p4_karplus_t *ks, float sample_rate);
void  p4_ks_pluck(p4_karplus_t *ks, float freq_hz, float velocity, float brightness, float damping);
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

void  p4_modal_init(p4_modal_bank_t *m, float sample_rate);
void  p4_modal_tune(p4_modal_bank_t *m, float base_freq_hz, float structure, float brightness, float damping);
float p4_modal_process(p4_modal_bank_t *m, float exciter);

#ifdef __cplusplus
}
#endif
