#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "p4synth/p4_display.h"
#include "p4synth/p4_ui_widgets.h"
#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_wt_ui.h
 * @brief Ready-to-Use RGB565 Wavetable UI Widget Kit (3D Cascade, Freehand & Section Editor,
 *        FFT Harmonic Painter, Live Warp Scope, and Keyframe Filmstrip).
 *
 * Works seamlessly on both 1280x720 Waveshare 7" DSI Touch displays, 240x240 WebUI
 * Virtual Displays, and the Emscripten WebAssembly browser preview.
 */

typedef struct {
    uint16_t bg;
    uint16_t grid;
    uint16_t border;
    uint16_t wave_col;       /* Primary active waveform trace */
    uint16_t ghost_col;      /* Unwarped / raw stroke ghost trace */
    uint16_t accent_col;     /* Active slice / handle / morph highlight */
    uint16_t handle_col;     /* Section tension / phase handle */
    uint16_t guard_ok_col;   /* Seam continuity guardrail indicator */
    uint16_t text_col;
} p4_wt_ui_theme_t;

/** @brief Return a crisp default studio-dark cyan/amber theme. */
p4_wt_ui_theme_t p4_wt_ui_theme_default(void);

/* ============================================================================
 * 1. Isometric 2.5D / 3D Wavetable Cascade Viewer (1D Horizon Occlusion)
 * ============================================================================ */

typedef struct {
    p4_ui_rect_t      rect;
    const char       *title;         /* Optional header title (defaults to "3D TABLE") */
    float             morph;         /* 0.0 .. 1.0 */
    float             warp;          /* -1.0 .. +1.0 */
    p4_wt_warp_mode_t warp_mode;
    uint8_t           max_slices;    /* Default 16 (clamped 4..32) */
    bool              dragging;
    p4_wt_ui_theme_t  theme;
} p4_ui_wt_3d_view_t;

void p4_ui_wt_3d_init(p4_ui_wt_3d_view_t *v, p4_ui_rect_t rect);
void p4_ui_wt_3d_draw(const p4_ui_wt_3d_view_t *v, const p4_wavetable_bank_t *bank);
/** @brief Touch drag inside 3D view updates v->warp (X) and v->morph (Y); returns true if changed. */
bool p4_ui_wt_3d_touch(p4_ui_wt_3d_view_t *v, const p4_touch_event_t *ev);

/* ============================================================================
 * 2. Dual-Mode Freehand & Parametric Wave Section Touch Editor
 * ============================================================================ */

typedef enum {
    P4_WT_EDIT_FREEHAND = 0,
    P4_WT_EDIT_SECTIONS,
} p4_wt_edit_mode_t;

typedef struct {
    p4_ui_rect_t      rect;
    p4_wt_edit_mode_t mode;
    int16_t           last_idx;       /* Previous freehand sample index (-1 = none) */
    float             last_y;         /* Previous freehand amplitude */
    int8_t            drag_sec;       /* Active section index in SECTIONS mode (-1 = none) */
    int8_t            drag_part;      /* 0=end node (x,y), 1=mid tension handle, 2=start y0 */
    bool              dragging;
    p4_wt_ui_theme_t  theme;
} p4_ui_wt_wave_editor_t;

void p4_ui_wt_editor_init(p4_ui_wt_wave_editor_t *w, p4_ui_rect_t rect);
void p4_ui_wt_editor_draw(const p4_ui_wt_wave_editor_t *w, const p4_wt_editable_t *ed);
/**
 * @brief Handle touch down/move/up on the Wave Editor; automatically interpolates
 *        fast strokes, drags section breakpoints/tension handles, and commits click-free
 *        through guardrails -> 8-mip FFT -> atomic A/B swap. Returns true if waveform changed.
 */
bool p4_ui_wt_editor_touch(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed, const p4_touch_event_t *ev);
/** @brief Cycle the curve type of the currently selected/first section and re-commit. */
bool p4_ui_wt_editor_cycle_sec_type(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed);
/** @brief Split the longest (or active) section in two (up to P4_WT_MAX_SECTIONS) and re-commit. */
bool p4_ui_wt_editor_split_section(p4_ui_wt_wave_editor_t *w, p4_wt_editable_t *ed);

/* ============================================================================
 * 3. Interactive FFT Harmonic Magnitude & Phase Bar Editor (H1..H64)
 * ============================================================================ */

typedef struct {
    p4_ui_rect_t     rect;
    uint8_t          visible_bars;    /* 16, 32, or 64 (auto-clamped by rect width) */
    bool             show_phase;      /* Bottom 24% shows bipolar phase bars */
    bool             dragging;
    p4_wt_ui_theme_t theme;
} p4_ui_wt_harmonics_t;

void p4_ui_wt_harmonics_init(p4_ui_wt_harmonics_t *h, p4_ui_rect_t rect, uint8_t bars);
void p4_ui_wt_harmonics_draw(const p4_ui_wt_harmonics_t *h, const p4_wt_editable_t *ed);
bool p4_ui_wt_harmonics_touch(p4_ui_wt_harmonics_t *h, p4_wt_editable_t *ed, const p4_touch_event_t *ev);

/* ============================================================================
 * 4. Live Pre/Post-Warp Cycle Preview Scope
 * ============================================================================ */

void p4_ui_wt_draw_warp_scope(p4_ui_rect_t rect, const p4_wavetable_bank_t *bank,
                              float morph, p4_wt_warp_mode_t warp_mode, float warp,
                              const p4_wt_ui_theme_t *theme);

/* ============================================================================
 * 5. Multi-Frame Keyframe Filmstrip (Thumbnails + Selection)
 * ============================================================================ */

void p4_ui_wt_draw_filmstrip(p4_ui_rect_t rect, const p4_wt_editable_t *ed,
                             float live_morph, const p4_wt_ui_theme_t *theme);
/** @brief Hit-test filmstrip touch; updates ed->selected_frame and syncs harmonics if tapped. */
int  p4_ui_wt_touch_filmstrip(p4_ui_rect_t rect, p4_wt_editable_t *ed, const p4_touch_event_t *ev);

#ifdef __cplusplus
}
#endif
