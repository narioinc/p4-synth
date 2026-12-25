#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "p4synth/p4_display.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_ui_widgets.h
 * @brief Native RGB565 7" Touch Synth UI Widget Kit (X/Y Pad, Scope, Spectrum, ADSR, Chord Grid).
 *
 * Reusable, zero-allocation UI widgets rendered directly onto the Layer 1
 * RGB565 framebuffer (works natively on the 1280x720 Waveshare 7" DSI Touch LCD
 * as well as the WebUI Virtual Display). Each interactive widget provides both a
 * draw call and a hit-test/touch handler.
 */

typedef struct {
    int x, y, w, h;
} p4_ui_rect_t;

typedef struct {
    p4_ui_rect_t rect;
    float        x_val;        /*!< Normalized X position [0.0 .. 1.0] */
    float        y_val;        /*!< Normalized Y position [0.0 .. 1.0] */
    const char  *label_x;      /*!< Optional bottom X-axis caption */
    const char  *label_y;      /*!< Optional left Y-axis caption */
    uint16_t     accent_col;   /*!< Crosshair & puck RGB565 color */
} p4_ui_xypad_t;

typedef struct {
    p4_ui_rect_t rect;
    float        a, d, s, r;   /*!< Normalized ADSR parameters [0.0 .. 1.0] */
    int8_t       active_node;  /*!< Currently dragged node (-1=none, 0=A, 1=D/S, 2=R) */
    uint16_t     line_col;
} p4_ui_adsr_t;

/**
 * @brief Draw an interactive X/Y Kaoss / Morph pad with grid and glowing puck.
 */
void p4_ui_draw_xypad(const p4_ui_xypad_t *pad);

/**
 * @brief Handle a touch point on an X/Y pad; returns true if the touch fell inside and updated x_val/y_val.
 */
bool p4_ui_touch_xypad(p4_ui_xypad_t *pad, int tx, int ty);

/**
 * @brief Draw a rising-edge trigger-locked real-time audio oscilloscope.
 *
 * @param rect       Target screen rectangle.
 * @param samples    Mono float audio waveform [-1.0 .. +1.0].
 * @param count      Number of samples available (recommend >= 128 for trigger search).
 * @param trace_col  Waveform RGB565 color.
 */
void p4_ui_draw_scope(p4_ui_rect_t rect, const float *samples, uint32_t count, uint16_t trace_col);

/**
 * @brief Draw a real-time multi-band spectrum bar analyzer (bins normalized [0.0 .. 1.0]).
 */
void p4_ui_draw_spectrum(p4_ui_rect_t rect, const float *bins, uint16_t num_bins,
                         uint16_t bar_col, uint16_t peak_col);

/**
 * @brief Draw an interactive ADSR envelope editor with draggable breakpoints.
 */
void p4_ui_draw_adsr(const p4_ui_adsr_t *adsr);

/**
 * @brief Handle touch drag on the ADSR envelope editor; returns true if any ADSR value changed.
 */
bool p4_ui_touch_adsr(p4_ui_adsr_t *adsr, int tx, int ty, bool pressed);

/**
 * @brief Draw an isomorphic touch scale/chord pad grid (rows x cols) and highlight active_idx (-1 = none).
 */
void p4_ui_draw_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols,
                         int active_idx, uint16_t root_col, uint16_t pad_col);

/**
 * @brief Hit-test a touch point against a rows x cols pad grid; returns cell index [0..rows*cols-1] or -1.
 */
int p4_ui_touch_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols, int tx, int ty);

#ifdef __cplusplus
}
#endif
