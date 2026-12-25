#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_generative.h
 * @brief Generative & Euclidean Pattern Engine (Bjorklund, Turing Machine, Polymeter).
 *
 * Provides deterministic Euclidean rhythm generation, an iconic Music Thing
 * Turing Machine-style looping shift-register melody generator with controllable
 * bit-flip mutation probability, scale quantization, and polymetric clock dividers.
 */

#define P4_GEN_MAX_STEPS 64

typedef struct {
    uint16_t reg;            /*!< 16-bit shift register state */
    uint8_t  length;         /*!< Loop length in steps [2 .. 16] */
    float    lock_prob;      /*!< Probability [0.0=locked loop, 0.5=pure random, 1.0=inverted/double-loop] */
    uint8_t  root_note;      /*!< Scale root MIDI note (e.g., 48 = C3) */
    uint16_t scale_mask;     /*!< 12-bit pitch-class mask (bit 0=root .. bit 11=M7) */
    uint8_t  octave_span;    /*!< Melodic range in octaves [1 .. 4] */
    uint32_t rng_state;
} p4_turing_t;

typedef struct {
    uint8_t  divider;        /*!< Clock ticks per output pulse [1 .. 32] */
    uint8_t  counter;        /*!< Current tick counter */
    uint8_t  step;           /*!< Current step index within polymetric length */
    uint8_t  length;         /*!< Pattern length in steps [1 .. 64] */
    uint64_t pattern;        /*!< 64-bit trigger mask */
} p4_euclid_track_t;

/**
 * @brief Compute a Bjorklund Euclidean rhythm bitmask with k pulses evenly distributed across n steps.
 *
 * @param pulses   Number of active triggers k [0 .. steps].
 * @param steps    Total pattern length n [1 .. 64].
 * @param rotation Phase rotation offset in steps [0 .. steps-1].
 * @return 64-bit trigger mask (bit i == 1 means step i triggers).
 */
uint64_t p4_gen_euclidean(uint8_t pulses, uint8_t steps, uint8_t rotation);

/**
 * @brief Initialize a polymetric Euclidean track.
 */
void p4_euclid_track_init(p4_euclid_track_t *t, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t divider);

/**
 * @brief Advance a polymetric Euclidean track by one master clock tick; returns true on trigger.
 */
bool p4_euclid_track_tick(p4_euclid_track_t *t);

/**
 * @brief Initialize a Turing Machine looping shift-register melody generator.
 *
 * @param tm          Instance pointer.
 * @param seed        Non-zero PRNG & initial shift-register seed.
 * @param length      Loop length in steps [2 .. 16].
 * @param root_note   MIDI root note (e.g., 48 = C3).
 * @param scale_mask  12-bit scale bitmask (e.g., 0x05AD = natural minor, 0x0AB5 = major).
 */
void p4_turing_init(p4_turing_t *tm, uint32_t seed, uint8_t length, uint8_t root_note, uint16_t scale_mask);

/**
 * @brief Advance the Turing Machine by one step and return a scale-quantized MIDI note [0..127].
 */
uint8_t p4_turing_step(p4_turing_t *tm);

/**
 * @brief Return the current normalized CV [0.0 .. 1.0] from the Turing Machine's top 8 bits.
 */
float p4_turing_cv(const p4_turing_t *tm);

#ifdef __cplusplus
}
#endif
