#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_audio.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_modular.h
 * @brief Multi-Port Polyphonic Semi-Modular DSP Patchbay Engine (Core 0 Edit / Core 1 Audio).
 *
 * Designed for hardware-style patch-cord synthesizers on ESP32-P4:
 * - Up to 14 modules, 4 inputs & 3 outputs per module, 32 stackable patch cables.
 * - Up to 4 polyphonic voices: voice-scoped modules execute per active voice;
 *   global modules (LFO, Noise, FX/Out) execute once per block, broadcasting to
 *   poly inputs and summing from poly outputs automatically.
 * - Semi-modular normalling: each module callback receives `in_connected[]` so
 *   unpatched inputs can fall back to internal normalled routing.
 * - Automatic topological execution order (Kahn's sort) computed on Core 0;
 *   feedback loops cleanly use the previous block's output (1-block delay).
 * - Lock-free double-buffered plan swap + per-cable click-free gain smoothing.
 *
 * @note Real-Time Caveats (Core 1):
 *   - `p4_mod_process()` performs zero heap allocations and zero locks.
 *   - Call `p4_mod_commit()` on Core 0 after adding/removing cables to publish
 *     the new sorted routing plan atomically to Core 1.
 */

#define P4_MOD_MAX_MODULES  14
#define P4_MOD_MAX_IN       4
#define P4_MOD_MAX_OUT      3
#define P4_MOD_MAX_CABLES   32
#define P4_MOD_MAX_VOICES   4

typedef void (*p4_mod_fn_t)(
    int voice,
    const float * const in_bufs[P4_MOD_MAX_IN],
    const bool in_connected[P4_MOD_MAX_IN],
    float * const out_bufs[P4_MOD_MAX_OUT],
    size_t n,
    void *user_ctx
);

typedef struct {
    bool        used;
    bool        is_poly;        /*!< true = runs per active voice; false = global (voice 0) */
    char        name[16];
    uint8_t     num_in;
    uint8_t     num_out;
    p4_mod_fn_t fn;
    void       *user_ctx;
} p4_mod_desc_t;

typedef struct {
    bool    used;
    uint8_t src_mod;
    uint8_t src_port;
    uint8_t dst_mod;
    uint8_t dst_port;
    float   gain;               /*!< Target attenuverter [-1.0 .. +1.0] */
    uint8_t color_idx;          /*!< Visual cord palette index (0..7) */
} p4_mod_cable_t;

typedef struct {
    uint8_t        exec_order[P4_MOD_MAX_MODULES];
    uint8_t        exec_count;
    p4_mod_cable_t cables[P4_MOD_MAX_CABLES];
    uint8_t        cable_count;
} p4_mod_plan_t;

typedef struct {
    p4_mod_desc_t  mods[P4_MOD_MAX_MODULES];
    p4_mod_plan_t  plans[2];            /*!< Double-buffered lock-free plan */
    volatile uint8_t active_plan;       /*!< Index (0 or 1) read by Core 1 */
    uint8_t        staging_plan;        /*!< Index edited by Core 0 */
    uint8_t        num_voices;          /*!< Active voice budget (1..P4_MOD_MAX_VOICES) */
    bool           voice_active[P4_MOD_MAX_VOICES];
    float          cable_gain_cur[P4_MOD_MAX_CABLES]; /*!< Click-free slewed gains on Core 1 */
    /* Per-module, per-port, per-voice output buffers (16-byte aligned for SIMD) */
    float          out_buf[P4_MOD_MAX_MODULES][P4_MOD_MAX_OUT][P4_MOD_MAX_VOICES][P4_AUDIO_MAX_BLOCK_FRAMES] __attribute__((aligned(16)));
    /* Scratch input accumulation buffers (Core 1 only, 16-byte aligned) */
    float          in_scratch[P4_MOD_MAX_IN][P4_AUDIO_MAX_BLOCK_FRAMES] __attribute__((aligned(16)));
} p4_mod_graph_t;

/** @brief Allocate a 64-byte aligned modular graph in PSRAM (safe default — avoids filling internal DRAM). */
p4_mod_graph_t *p4_modular_create(uint8_t num_voices);

/** @brief Free a graph allocated with p4_modular_create(). */
void p4_modular_destroy(p4_mod_graph_t *g);

/** @brief Initialize a modular patchbay graph (call once before adding modules). */
void p4_modular_init(p4_mod_graph_t *g, uint8_t num_voices);

/** @brief Register a module in the graph. Returns module ID (0..13) or -1. */
int  p4_modular_add_module(p4_mod_graph_t *g, const char *name, bool is_poly,
                       uint8_t num_in, uint8_t num_out,
                       p4_mod_fn_t fn, void *user_ctx);

/** @brief Add a patch cable to the Core 0 staging plan. Returns cable slot (0..31) or -1. */
int  p4_modular_connect(p4_mod_graph_t *g, uint8_t src_mod, uint8_t src_port,
                    uint8_t dst_mod, uint8_t dst_port, float gain, uint8_t color_idx);

/** @brief Remove a cable by slot index from the Core 0 staging plan. */
void p4_modular_disconnect(p4_mod_graph_t *g, int cable_idx);

/** @brief Update a cable's attenuverter gain [-1.0..+1.0] in the staging plan. */
void p4_modular_set_cable_gain(p4_mod_graph_t *g, int cable_idx, float gain);

/** @brief Clear all patch cables in the Core 0 staging plan. */
void p4_modular_clear_cables(p4_mod_graph_t *g);

/**
 * @brief Topologically sort the staging plan (Kahn's algorithm) and atomically
 *        publish it to Core 1. Call on Core 0 after editing cables.
 */
void p4_modular_commit(p4_mod_graph_t *g);

/** @brief Get read-only pointer to the currently active cable list (for UI rendering). */
const p4_mod_plan_t *p4_modular_get_active_plan(const p4_mod_graph_t *g);

/** @brief Set active voice mask before running `p4_mod_process()` on Core 1. */
void p4_modular_set_voice_active(p4_mod_graph_t *g, int voice, bool active);

/** @brief Set number of voices (1 = mono, up to P4_MOD_MAX_VOICES = poly). */
void p4_modular_set_num_voices(p4_mod_graph_t *g, uint8_t num_voices);

/**
 * @brief Execute all modules and patch cables for one audio block on Core 1.
 *        Zero heap allocations; feedback cycles read previous block's output.
 */
void p4_modular_process(p4_mod_graph_t *g, size_t n);

#ifdef __cplusplus
}
#endif
