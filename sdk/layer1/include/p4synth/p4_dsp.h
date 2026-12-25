#pragma once

#include <stdint.h>
#include <stddef.h>
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_dsp.h
 * @brief Ready-to-play 16-voice polyphonic virtual-analog synthesizer engine.
 *
 * Includes PolyBLEP bandlimited oscillators, sub-oscillator, resonant low-pass
 * filter, ADSR envelope, LFO modulation, and stereo ping-pong delay. Drop its
 * render callback straight into p4_audio_config_t for an instant poly synth.
 */

#define P4_POLY_MAX_VOICES 16

/* Canonical Layer 1 Control IDs for the built-in P4 Poly Synth */
enum {
    P4_POLY_CTRL_WAVEFORM   = 100, /* 0..1 -> Saw / Square / Tri / Sine */
    P4_POLY_CTRL_SUB_MIX    = 101, /* Sub-oscillator level */
    P4_POLY_CTRL_DETUNE     = 102, /* Unison/sub detune */
    P4_POLY_CTRL_CUTOFF     = 103, /* Filter cutoff (CC 74) */
    P4_POLY_CTRL_RESONANCE  = 104, /* Filter resonance (CC 71) */
    P4_POLY_CTRL_ATTACK     = 105, /* Amp attack */
    P4_POLY_CTRL_DECAY      = 106, /* Amp decay */
    P4_POLY_CTRL_SUSTAIN    = 107, /* Amp sustain */
    P4_POLY_CTRL_RELEASE    = 108, /* Amp release */
    P4_POLY_CTRL_LFO_RATE   = 109, /* LFO rate */
    P4_POLY_CTRL_LFO_DEPTH  = 110, /* LFO filter/pitch depth (CC 1) */
    P4_POLY_CTRL_DELAY_TIME = 111, /* Stereo ping-pong delay time */
    P4_POLY_CTRL_DELAY_FB   = 112, /* Delay feedback */
    P4_POLY_CTRL_DELAY_MIX  = 113, /* Delay wet mix */
    P4_POLY_CTRL_VOLUME     = 114, /* Master headphone volume (CC 7) */
};

typedef struct p4_poly_synth p4_poly_synth_t;

/** @brief Initialize a polyphonic VA synth instance at sample_rate Hz. */
void p4_poly_synth_init(p4_poly_synth_t *synth, uint32_t sample_rate);
/** @brief Register all canonical P4_POLY_CTRL_* knobs/sliders with p4_controls. */
void p4_poly_synth_register_controls(void);
/** @brief Return pointer to the SDK's built-in singleton poly synth instance. */
p4_poly_synth_t *p4_poly_synth_default(void);

/**
 * @brief Core 1 audio render callback (compatible with p4_audio_render_cb_t).
 * @param left,right  Stereo float output buffers (num_frames samples each).
 * @param events      Sample-offset-stamped MIDI/control events for this block.
 * @param user_ctx    Pointer to p4_poly_synth_t (NULL uses p4_poly_synth_default()).
 */
void p4_poly_synth_render(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx
);

#ifdef __cplusplus
}
#endif
