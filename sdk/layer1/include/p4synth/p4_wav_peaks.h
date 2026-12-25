#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_ui_widgets.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_wav_peaks.h
 * @brief Multi-Resolution Waveform Peak Cache & 60 FPS RGB565 Waveform Renderer.
 *
 * Precomputes signed int8 min/max peak pairs (512 bins) of any PSRAM sample in
 * <2 ms so the 7" DSI touchscreen (or WebUI Virtual Display) can render zoomable
 * waveforms with slice markers, loop region shading, and live playhead cursors
 * without scanning megabytes of PSRAM every frame.
 */

#define P4_WAV_PEAKS_BINS 512

typedef struct {
    int8_t   min_v[P4_WAV_PEAKS_BINS]; /*!< Normalized min peak [-127 .. +127] */
    int8_t   max_v[P4_WAV_PEAKS_BINS]; /*!< Normalized max peak [-127 .. +127] */
    uint32_t src_frames;               /*!< Total frames represented by this cache */
    bool     valid;
} p4_wav_peaks_t;

/**
 * @brief Build a 512-bin min/max peak cache from a mono float32 sample buffer.
 */
void p4_wav_peaks_build(p4_wav_peaks_t *pk, const float *pcm, uint32_t num_frames);

/**
 * @brief Draw the cached waveform onto the Layer 1 RGB565 framebuffer with optional
 *        zoom window [view_start..view_end], slice markers, and live playhead cursor.
 *
 * @param pk              Precomputed peak cache.
 * @param rect            Target display rectangle.
 * @param view_start      Normalized zoom window start [0.0 .. 1.0].
 * @param view_end        Normalized zoom window end (view_start .. 1.0].
 * @param playhead_norm   Normalized live playhead position [0.0 .. 1.0] (< 0 hides cursor).
 * @param slice_starts    Optional array of slice start frame indices (may be NULL).
 * @param num_slices      Number of entries in slice_starts.
 * @param active_slice    Highlighted slice index (-1 = none).
 * @param wave_col        Waveform fill RGB565 color.
 */
void p4_wav_peaks_draw(const p4_wav_peaks_t *pk, p4_ui_rect_t rect,
                       float view_start, float view_end,
                       float playhead_norm,
                       const uint32_t *slice_starts, uint8_t num_slices,
                       int active_slice, uint16_t wave_col);

#ifdef __cplusplus
}
#endif
