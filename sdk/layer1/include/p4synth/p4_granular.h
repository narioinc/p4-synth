#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_granular.h
 * @brief Real-time PSRAM Granular Synthesizer, Polyphonic Cloud Engine & Live Freeze/Overdub.
 *
 * Uses a PSRAM-resident circular mono or stereo audio buffer (2–16 seconds at 48 kHz)
 * with up to P4_GRANULAR_MAX_GRAINS (32) overlapping windowed grains.
 * Supports:
 *   - 6 grain window shapes + continuous asymmetric window tilt/skew morphing
 *   - 8 musical scale quantizers + octave-shimmer grain probability
 *   - Micro-loop region (loop_start..loop_end) + auto-scan playhead
 *   - Live audio input capture, sound-on-sound overdub, and instant freeze
 *   - Polyphonic 6-voice MIDI granular synth wrapper (p4_granular_poly_t)
 *   - Lock-free visualization telemetry (p4_granular_get_vis) for 30 FPS UIs
 */

#define P4_GRANULAR_MAX_GRAINS   32
#define P4_GRANULAR_VIS_BINS     256
#define P4_GRANULAR_POLY_VOICES  6

typedef enum {
    P4_GRAIN_WIN_HANN = 0,   /*!< Raised-cosine Hann window: smooth spectral sidelobes */
    P4_GRAIN_WIN_TUKEY,      /*!< Flat-top Tukey (alpha=0.5): preserves transient punch */
    P4_GRAIN_WIN_TRIANGLE,   /*!< Bartlett triangular window: constant-sum at 50% overlap */
    P4_GRAIN_WIN_EXP_DECAY,  /*!< Fast-attack exponential-decay percussive grain */
    P4_GRAIN_WIN_GAUSSIAN,   /*!< Bell-curve Gaussian window: ultra-clean harmonic purity */
    P4_GRAIN_WIN_REV_EXP,    /*!< Slow-swell reverse-exponential ambient grain */
    P4_GRAIN_WIN_COUNT,
} p4_grain_window_t;

typedef enum {
    P4_GRAIN_SCALE_OFF = 0,  /*!< Continuous unquantized pitch jitter */
    P4_GRAIN_SCALE_CHROM,    /*!< Chromatic semitones */
    P4_GRAIN_SCALE_OCTAVES,  /*!< Pure octaves (-24, -12, 0, +12, +24) */
    P4_GRAIN_SCALE_FIFTHS,   /*!< Open fifths & octaves (0, 7, 12, 19, 24) */
    P4_GRAIN_SCALE_MIN_PENT, /*!< Minor Pentatonic (0, 3, 5, 7, 10) */
    P4_GRAIN_SCALE_MAJOR,    /*!< Major / Ionian (0, 2, 4, 5, 7, 9, 11) */
    P4_GRAIN_SCALE_DORIAN,   /*!< Dorian mode (0, 2, 3, 5, 7, 9, 10) */
    P4_GRAIN_SCALE_LYDIAN,   /*!< Dreamy Lydian mode (0, 2, 4, 6, 7, 9, 11) */
    P4_GRAIN_SCALE_COUNT,
} p4_grain_scale_t;

typedef struct {
    float position;          /*!< Normalized readhead position in buffer [0.0 .. 1.0] */
    float grain_ms;          /*!< Grain duration in milliseconds [5.0 .. 500.0] */
    float density_hz;        /*!< Grain spawn rate in grains/sec [0.5 .. 80.0] */
    float pitch_semitones;   /*!< Pitch transposition in semitones [-24.0 .. +24.0] */
    float pitch_jitter;      /*!< Random per-grain pitch deviation in semitones [0.0 .. 12.0] */
    float spray;             /*!< Random per-grain position scatter [0.0 .. 1.0] */
    float stereo_spread;     /*!< Random per-grain stereo pan width [0.0 .. 1.0] */
    float reverse_prob;      /*!< Probability a spawned grain plays backwards [0.0 .. 1.0] */
    float feedback;          /*!< Wet cloud feedback into live capture buffer [0.0 .. 0.85] */
    float mix;               /*!< Dry/wet blend [0.0 = dry, 1.0 = full granular cloud] */
    p4_grain_window_t window;/*!< Window shape applied to every active grain */
    bool freeze;             /*!< When true, stops writing incoming audio to freeze the cloud */
    /* Extended v2 parameters (zero-init safe for legacy callers) */
    float window_tilt;       /*!< Window skew [0.05..0.95] (0 = default 0.5 symmetric) */
    p4_grain_scale_t scale;  /*!< Harmonic pitch quantizer scale for pitch_jitter */
    float octave_prob;       /*!< Probability of +12/-12 st harmonic shimmer grain [0.0 .. 1.0] */
    float loop_start;        /*!< Micro-loop region start [0.0 .. 1.0] */
    float loop_end;          /*!< Micro-loop region end [0.0 .. 1.0] (<= loop_start means 1.0) */
    float scan_speed;        /*!< Auto-scrub playhead rate [-2.0 .. +2.0] cycles/4s (0 = manual) */
    float overdub_mix;       /*!< Sound-on-sound live overdub retention [0.0 .. 0.95] */
} p4_granular_params_t;

typedef struct {
    bool     active;
    uint8_t  voice_id;       /*!< Owning poly voice index (0 for mono engine) */
    float    read_pos;       /*!< Fractional sample index inside buffer */
    float    read_inc;       /*!< Per-sample playback stride (signed for reverse grains) */
    float    env_phase;      /*!< Normalized envelope phase [0.0 .. 1.0] */
    float    env_inc;        /*!< 1.0f / grain_length_samples */
    float    pan_l;          /*!< Equal-power left gain */
    float    pan_r;          /*!< Equal-power right gain */
    float    gain;           /*!< Per-grain velocity / amp scalar */
    float    vis_pan;        /*!< Normalized pan [0..1] for visualization */
    float    vis_pitch;      /*!< Normalized pitch offset [-1..+1] for visualization */
} p4_grain_voice_t;

typedef struct {
    int16_t             *buf;          /*!< PSRAM mono or Left int16_t circular buffer */
    int16_t             *buf_r;        /*!< Optional PSRAM Right int16_t buffer (NULL = mono) */
    uint32_t             buf_frames;   /*!< Allocated buffer capacity in audio frames */
    uint32_t             content_frames;/*!< Active loaded sample length (<= buf_frames) */
    uint32_t             write_pos;    /*!< Current circular write index */
    float                sample_rate;  /*!< Sample rate in Hz (e.g., 48000.0f) */
    float                spawn_accum;  /*!< Phase accumulator for grain scheduler */
    float                scan_pos;     /*!< Auto-scan normalized playhead [0.0 .. 1.0] */
    uint32_t             rng_state;    /*!< Lock-free xorshift32 PRNG state */
    float                fb_l;         /*!< Previous feedback sample L */
    float                fb_r;         /*!< Previous feedback sample R */
    p4_granular_params_t params;
    p4_grain_voice_t     grains[P4_GRANULAR_MAX_GRAINS];
    uint8_t              wave_peaks[P4_GRANULAR_VIS_BINS]; /*!< Precomputed waveform envelope [0..127] */
} p4_granular_t;

typedef struct {
    float   pos_norm;   /*!< [0..1] inside active content */
    float   age_norm;   /*!< [0..1] envelope progress */
    float   pan;        /*!< [0..1] L..R */
    float   pitch_norm; /*!< [-1..+1] */
    bool    reverse;
} p4_grain_vis_item_t;

typedef struct {
    uint8_t             active_count;
    float               playhead_norm;
    float               loop_start;
    float               loop_end;
    p4_grain_vis_item_t grains[P4_GRANULAR_MAX_GRAINS];
    uint8_t             wave_peaks[P4_GRANULAR_VIS_BINS];
} p4_granular_vis_t;

/* Polyphonic 6-Voice Granular Synth Wrapper */
typedef struct {
    bool     active;
    bool     gate;
    uint8_t  note;
    float    velocity;
    float    pitch_ratio;
    float    env;
    uint8_t  env_stage;  /* 0=idle, 1=attack, 2=decay, 3=sustain, 4=release */
    float    spawn_accum;
    uint32_t age_ticks;
} p4_gran_poly_voice_t;

typedef struct {
    p4_granular_t       *engine;     /*!< Shared stereo/mono PSRAM granular engine */
    float                attack_s;
    float                decay_s;
    float                sustain_lvl;
    float                release_s;
    bool                 drone_hold; /*!< When true, continuously spawns at base pitch */
    uint32_t             tick_counter;
    p4_gran_poly_voice_t voices[P4_GRANULAR_POLY_VOICES];
} p4_granular_poly_t;

/* Core Mono/Stereo Engine Lifecycle */
esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds);
esp_err_t p4_granular_init_stereo(p4_granular_t *g, float sample_rate, float max_seconds);
void p4_granular_free(p4_granular_t *g);
void p4_granular_reset(p4_granular_t *g);

/* Sample Loading & Waveform Peak Extraction */
void p4_granular_load_pcm(p4_granular_t *g, const int16_t *pcm, uint32_t num_frames);
void p4_granular_load_stereo_pcm(p4_granular_t *g, const int16_t *pcm_l, const int16_t *pcm_r, uint32_t num_frames);
void p4_granular_load_float(p4_granular_t *g, const float *pcm_l, const float *pcm_r, uint32_t num_frames);
void p4_granular_rebuild_peaks(p4_granular_t *g);

/* Parameters & Real-Time Processing */
void p4_granular_set_params(p4_granular_t *g, const p4_granular_params_t *params);
void p4_granular_process(p4_granular_t *g,
                         const float *in_l, const float *in_r,
                         float *out_l, float *out_r,
                         uint32_t frames);

/* Lock-Free Visualization Telemetry */
void p4_granular_get_vis(const p4_granular_t *g, p4_granular_vis_t *out);

/* Polyphonic 6-Voice Granular Synth API */
void p4_granular_poly_init(p4_granular_poly_t *poly, p4_granular_t *shared_engine);
void p4_granular_poly_set_adsr(p4_granular_poly_t *poly, float attack_s, float decay_s,
                               float sustain_lvl, float release_s);
void p4_granular_poly_set_hold(p4_granular_poly_t *poly, bool hold);
void p4_granular_poly_note_on(p4_granular_poly_t *poly, uint8_t note, float velocity);
void p4_granular_poly_note_off(p4_granular_poly_t *poly, uint8_t note);
void p4_granular_poly_all_notes_off(p4_granular_poly_t *poly);
void p4_granular_poly_process(p4_granular_poly_t *poly,
                              const float *live_in_l, const float *live_in_r,
                              float *out_l, float *out_r,
                              uint32_t frames);

#ifdef __cplusplus
}
#endif
