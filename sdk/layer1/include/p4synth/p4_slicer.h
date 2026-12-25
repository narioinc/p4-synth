#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_slicer.h
 * @brief Auto Transient / Beat Slicer & 8-Voice Polyphonic Chop Player (MPC / Octatrack-Style).
 *
 * Detects rhythmic onsets via dual-window energy/high-frequency flux with
 * automatic zero-crossing snapping, or chops evenly into 4/8/16/32 grid slices.
 * Supports per-slice pitch, reverse, gain, pan, one-shot/gate, choke groups,
 * and click-free micro-fade envelopes on Core 1.
 */

#define P4_SLICER_MAX_SLICES 32
#define P4_SLICER_MAX_VOICES 8

typedef struct {
    uint32_t start;          /*!< Slice start frame in source PCM buffer */
    uint32_t end;            /*!< Slice end frame (exclusive) */
    float    pitch_semi;     /*!< Per-slice pitch shift in semitones [-24 .. +24] */
    float    gain;           /*!< Linear slice gain [0.0 .. 2.0] */
    float    pan;            /*!< Stereo pan [-1.0 .. +1.0] */
    uint8_t  choke_group;    /*!< 0 = polyphonic, 1..8 = chokes any active voice in same group */
    bool     reverse;        /*!< Play slice backwards from end -> start */
    bool     one_shot;       /*!< True = play full slice on trigger; false = gate-controlled */
} p4_slice_t;

typedef struct {
    bool     active;
    uint8_t  slice_idx;
    uint8_t  choke_group;
    double   pos;
    double   inc;
    float    env;
    float    vel;
    float    pan_l;
    float    pan_r;
    bool     releasing;
    uint32_t age;
} p4_slice_voice_t;

typedef struct {
    const float     *pcm;        /*!< External mono float32 sample buffer (PSRAM) */
    uint32_t         num_frames;
    float            sample_rate;
    uint8_t          num_slices;
    uint32_t         fade_frames; /*!< Micro-fade length at slice edges (default 96 = 2 ms @ 48 kHz) */
    p4_slice_t       slices[P4_SLICER_MAX_SLICES];
    p4_slice_voice_t voices[P4_SLICER_MAX_VOICES];
    uint32_t         age_counter;
} p4_slicer_t;

/**
 * @brief Bind slicer to a mono float32 PCM sample buffer.
 */
void p4_slicer_init(p4_slicer_t *s, const float *pcm, uint32_t num_frames, float sample_rate);

/**
 * @brief Chop sample into equal grid slices (e.g. 4, 8, 16, or 32) with zero-crossing snap.
 * @param s           Slicer instance.
 * @param num_slices  Desired chop count [1 .. P4_SLICER_MAX_SLICES].
 * @param choke_grp   Choke group assigned to all slices (1 = classic MPC mono chop, 0 = poly).
 */
uint8_t p4_slicer_slice_grid(p4_slicer_t *s, uint8_t num_slices, uint8_t choke_grp);

/**
 * @brief Auto-detect drum/melodic transients using dual-window energy & HF flux.
 * @param s             Slicer instance.
 * @param sensitivity   Detection sensitivity [0.0 = only loudest hits, 1.0 = sensitive].
 * @param min_gap_ms    Minimum spacing between adjacent slices in ms (e.g. 60.0f).
 * @param max_slices    Cap on detected slices [1 .. P4_SLICER_MAX_SLICES].
 * @param choke_grp     Choke group assigned to detected slices.
 * @return Number of slices created.
 */
uint8_t p4_slicer_slice_transients(p4_slicer_t *s, float sensitivity, float min_gap_ms,
                                   uint8_t max_slices, uint8_t choke_grp);

/**
 * @brief Trigger slice_idx [0 .. num_slices-1] with velocity [0.0 .. 1.0] (honors choke groups).
 */
void p4_slicer_trigger(p4_slicer_t *s, uint8_t slice_idx, float velocity);

/**
 * @brief Release a gated (non-one-shot) slice voice.
 */
void p4_slicer_release(p4_slicer_t *s, uint8_t slice_idx);

/**
 * @brief Stop all active slice voices immediately.
 */
void p4_slicer_stop_all(p4_slicer_t *s);

/**
 * @brief Render all active slice voices into stereo out_l / out_r (additive, Core 1 safe).
 */
void p4_slicer_render_add(p4_slicer_t *s, float *out_l, float *out_r, uint32_t frames);

#ifdef __cplusplus
}
#endif
