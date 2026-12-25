#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_profiler.h
 * @brief Real-Time DSP CPU Profiler, Memory Watermark & Audio Health Monitor.
 *
 * Measures per-module audio callback execution time in microseconds on Core 1
 * with near-zero overhead (uses esp_timer_get_time()), tracks peak/average CPU
 * utilization against the real-time DMA block budget (e.g. 1333 us for 64 frames
 * at 48 kHz), monitors internal SRAM & PSRAM free watermarks and xruns, and
 * formats a compact 1-line HUD string for the 7" display or WebUI telemetry.
 */

#define P4_PROF_MAX_SLOTS 16

typedef struct {
    const char *name;
    uint32_t    last_us;       /*!< Most recent block duration in microseconds */
    float       avg_us;        /*!< Exponentially smoothed duration in microseconds */
    uint32_t    peak_us;       /*!< Peak duration since last reset */
    uint64_t    start_us;      /*!< Internal scratch timestamp */
} p4_prof_slot_t;

typedef struct {
    float          budget_us;       /*!< Audio block real-time deadline in us (frames / sr * 1e6) */
    uint32_t       xruns;           /*!< Count of blocks exceeding budget_us */
    uint32_t       free_sram_kb;    /*!< Current free internal SRAM (KB) */
    uint32_t       min_sram_kb;     /*!< Minimum-ever free internal SRAM (KB) */
    uint32_t       free_psram_kb;   /*!< Current free PSRAM (KB) */
    float          total_cpu_pct;   /*!< Smoothed total audio CPU load [0.0 .. 100.0+] */
    uint8_t        num_slots;
    p4_prof_slot_t slots[P4_PROF_MAX_SLOTS];
} p4_profiler_t;

/**
 * @brief Initialize the real-time DSP profiler for a given sample rate and DMA block size.
 */
void p4_profiler_init(p4_profiler_t *p, uint32_t sample_rate, uint16_t block_frames);

/**
 * @brief Register a named DSP stage (e.g. "OSC", "FILTER", "FX", "MIXER"); returns slot ID [0..15] or -1.
 */
int p4_profiler_register_slot(p4_profiler_t *p, const char *name);

/**
 * @brief Mark start of a DSP stage inside the Core 1 audio callback.
 */
void p4_profiler_begin(p4_profiler_t *p, int slot_id);

/**
 * @brief Mark end of a DSP stage and update avg/peak microsecond counters.
 */
void p4_profiler_end(p4_profiler_t *p, int slot_id);

/**
 * @brief End-of-block summary update: computes total_cpu_pct and increments xruns if over budget.
 */
void p4_profiler_commit_block(p4_profiler_t *p, uint32_t total_block_us);

/**
 * @brief Refresh internal SRAM and PSRAM heap watermarks (call from Core 0 UI/telemetry task, NOT Core 1).
 */
void p4_profiler_sample_memory(p4_profiler_t *p);

/**
 * @brief Reset peak durations and xrun counter.
 */
void p4_profiler_reset_peaks(p4_profiler_t *p);

/**
 * @brief Format a compact 1-line status HUD string (e.g. "CPU 18.4% | XR 0 | SRAM 210K | PSRAM 28.4M").
 */
void p4_profiler_format_hud(const p4_profiler_t *p, char *out_buf, size_t max_len);

#ifdef __cplusplus
}
#endif
