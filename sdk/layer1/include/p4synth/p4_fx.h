#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ============================================================================
 * 1. Zero-Delay Feedback (ZDF) 4-Pole Moog Ladder Filter (24 dB/oct)
 * ============================================================================ */
typedef struct {
    float sr;
    float s[4];
    float cutoff_hz;
    float reso;      /* 0.0 .. 1.0 (self-oscillates smoothly near 0.95) */
    float drive;     /* 1.0 .. 4.0 input saturation */
} p4_moog_ladder_t;

void  p4_moog_init(p4_moog_ladder_t *f, float sample_rate);
void  p4_moog_set(p4_moog_ladder_t *f, float cutoff_hz, float reso, float drive);
float p4_moog_process(p4_moog_ladder_t *f, float x);

/* ============================================================================
 * 2. Cytomic / TPT Trapezoidal State-Variable Filter (LP / BP / HP / Notch)
 * ============================================================================ */
typedef enum {
    P4_SVF_LP = 0,
    P4_SVF_BP,
    P4_SVF_HP,
    P4_SVF_NOTCH,
} p4_svf_mode_t;

typedef struct {
    float sr;
    float ic1eq, ic2eq;
    float g, k, a1, a2, a3;
} p4_cytomic_svf_t;

void  p4_svf_init(p4_cytomic_svf_t *f, float sample_rate);
void  p4_svf_set(p4_cytomic_svf_t *f, float cutoff_hz, float q);
float p4_svf_process(p4_cytomic_svf_t *f, float x, p4_svf_mode_t mode);

/* ============================================================================
 * 3. 4-Tap Stereo BBD Chorus / Ensemble (Juno-106 / Dimension-D style)
 * ============================================================================ */
#define P4_CHORUS_BUF_LEN 2048

typedef struct {
    float sr;
    float buf_l[P4_CHORUS_BUF_LEN];
    float buf_r[P4_CHORUS_BUF_LEN];
    uint32_t wr;
    float phase;
    float rate_hz;   /* 0.1 .. 5.0 Hz */
    float depth_ms;  /* 0.5 .. 8.0 ms */
    float mix;       /* 0.0 .. 1.0 */
} p4_chorus_t;

void p4_chorus_init(p4_chorus_t *c, float sample_rate);
void p4_chorus_set(p4_chorus_t *c, float rate_hz, float depth_ms, float mix);
void p4_chorus_process_block(p4_chorus_t *c, float *left, float *right, size_t n);

/* ============================================================================
 * 4. Stereo Tape Delay with Wow/Flutter LFO & Soft Saturation (PSRAM-backed)
 * ============================================================================ */
typedef struct {
    float sr;
    float *buf_l;
    float *buf_r;
    uint32_t max_frames;
    uint32_t wr;
    float wow_phase;
    float delay_ms;   /* 20 .. 2000 ms */
    float feedback;   /* 0.0 .. 0.92 */
    float mix;        /* 0.0 .. 1.0 */
    float flutter;    /* 0.0 .. 1.0 */
    float tone_lp_l, tone_lp_r;
} p4_tape_delay_t;

bool p4_tape_delay_init(p4_tape_delay_t *d, float sample_rate, uint32_t max_ms);
void p4_tape_delay_set(p4_tape_delay_t *d, float delay_ms, float feedback, float mix, float flutter);
void p4_tape_delay_process_block(p4_tape_delay_t *d, float *left, float *right, size_t n);

/* ============================================================================
 * 5. 4x4 Hadamard Feedback Delay Network (FDN) Stereo Reverb (PSRAM-backed)
 * ============================================================================ */
#define P4_FDN_LINES 4

typedef struct {
    float sr;
    float *line[P4_FDN_LINES];
    uint32_t len[P4_FDN_LINES];
    uint32_t idx[P4_FDN_LINES];
    float damp_lp[P4_FDN_LINES];
    float decay;     /* 0.1 .. 0.96 */
    float damping;   /* 0.0 .. 0.95 */
    float mix;       /* 0.0 .. 1.0 */
} p4_fdn_reverb_t;

bool p4_fdn_reverb_init(p4_fdn_reverb_t *r, float sample_rate);
void p4_fdn_reverb_set(p4_fdn_reverb_t *r, float decay, float damping, float mix);
void p4_fdn_reverb_process_block(p4_fdn_reverb_t *r, float *left, float *right, size_t n);

/* ============================================================================
 * 6. Stereo Master Bus Compressor / Soft Limiter
 * ============================================================================ */
typedef struct {
    float sr;
    float env;
    float threshold; /* 0.1 .. 1.0 */
    float ratio;     /* 1.0 .. 20.0 */
    float makeup;    /* 1.0 .. 4.0 */
    float atk_coef;
    float rel_coef;
} p4_compressor_t;

void p4_comp_init(p4_compressor_t *c, float sample_rate);
void p4_comp_set(p4_compressor_t *c, float threshold, float ratio, float attack_ms, float release_ms, float makeup);
void p4_comp_process_block(p4_compressor_t *c, float *left, float *right, size_t n);

#ifdef __cplusplus
}
#endif
