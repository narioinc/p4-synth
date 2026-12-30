#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_physical.h
 * @brief Acoustic Waveguide Physical Modeling Engine (Bowed String, Blown Flute, Brass Bore).
 *
 * Zero-allocation, IRAM-safe Core 1 waveguide instruments driven by continuous
 * pressure/velocity/embouchure excitation (ideal for touch pressure, breath CC,
 * MPE slide/pressure, or guitar envelope followers).
 */

#define P4_PHYS_DELAY_LEN  1024  /* Power of 2: covers down to ~47 Hz @ 48 kHz */
#define P4_PHYS_DELAY_MSK  (P4_PHYS_DELAY_LEN - 1U)

typedef enum {
    P4_PHYS_BOWED_STRING = 0, /*!< Helmholtz stick-slip bow-table dual waveguide string */
    P4_PHYS_FLUTE,            /*!< Jet-driven cylindrical air-column bore + embouchure */
    P4_PHYS_BRASS,            /*!< Resonant lip-reed coupled to flared brass bore + bell */
} p4_phys_model_t;

typedef struct {
    p4_phys_model_t model;
    float           pressure;     /*!< Bow force / breath pressure / lip drive [0.0 .. 1.0] */
    float           position;     /*!< Bow position / embouchure ratio / lip tension [0.05 .. 0.95] */
    float           damping;      /*!< High-frequency bore/string reflection damping [0.0 .. 0.95] */
    float           brightness;   /*!< Output body/bell brightness [0.0 .. 1.0] */
    float           breath_noise; /*!< Rosin / air jet / lip buzz turbulence [0.0 .. 1.0] */
    float           vibrato_hz;   /*!< Vibrato LFO rate in Hz [0.0 .. 12.0] */
    float           vibrato_depth;/*!< Vibrato pitch depth in semitones [0.0 .. 1.0] */
} p4_physical_params_t;

typedef struct {
    float                sample_rate;
    bool                 active;
    bool                 gate;
    float                freq_hz;
    float                vel;
    float                env;
    float                vib_phase;
    uint32_t             rng;

    /* Primary & secondary fractional waveguide delay lines (~8 KB total) */
    float                dl_a[P4_PHYS_DELAY_LEN];
    float                dl_b[P4_PHYS_DELAY_LEN];
    uint32_t             wr_a;
    uint32_t             wr_b;

    /* Reflection filter, DC blocker & brass lip-reed 2nd-order state */
    float                lp_state;
    float                dc_x1, dc_y1;
    float                lip_y1, lip_y2;

    p4_physical_params_t params;
} p4_physical_voice_t;

/**
 * @brief Initialize a physical modeling waveguide voice (zero heap allocation).
 */
void p4_physical_init(p4_physical_voice_t *v, float sample_rate, p4_phys_model_t model);

/**
 * @brief Update acoustic excitation & damping parameters with safe clamping.
 */
void p4_physical_set_params(p4_physical_voice_t *v, const p4_physical_params_t *params);

/**
 * @brief Trigger a note at freq_hz with velocity [0.0 .. 1.0].
 */
void p4_physical_note_on(p4_physical_voice_t *v, float freq_hz, float velocity);

/**
 * @brief Release continuous bow/breath excitation (allows natural acoustic tail decay).
 */
void p4_physical_note_off(p4_physical_voice_t *v);

/**
 * @brief Smoothly bend pitch in Hz while note is held (MPE / guitar pitch follower).
 */
void p4_physical_set_freq(p4_physical_voice_t *v, float freq_hz);

/**
 * @brief Render mono acoustic waveguide audio and ADD into out[0..frames-1] (IRAM_ATTR, Core 1 safe).
 */
void p4_physical_render_add(p4_physical_voice_t *v, float *out, size_t frames);

#ifdef __cplusplus
}
#endif
