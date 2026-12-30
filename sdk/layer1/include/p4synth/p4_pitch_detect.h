#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_pitch_detect.h
 * @brief Real-Time YIN Fundamental Pitch & MIDI Note Tracker (Guitar, Bass, Vocals).
 *
 * Implements the YIN Cumulative Mean Normalized Difference Function (CMNDF)
 * pitch estimator with 2x anti-aliased decimation (24 kHz analysis rate @ 48 kHz
 * audio) and parabolic sub-sample interpolation (< 0.5 cent accuracy across
 * 75 Hz .. 1500 Hz, covering guitar E2..E6 and vocals in ~10.6 ms latency).
 * Zero heap allocation; safe to run inside Core 1 audio blocks or a Core 0 task.
 */

#define P4_YIN_BUF_LEN   640   /* 640 decimated samples @ 24 kHz = 26.6 ms ring */
#define P4_YIN_WIN_LEN   256   /* 10.67 ms integration window */
#define P4_YIN_MAX_TAU   320   /* Down to 75 Hz @ 24 kHz (covers guitar low E2 = 82.4 Hz) */
#define P4_YIN_MIN_TAU   16    /* Up to 1500 Hz @ 24 kHz */

typedef struct {
    float   freq_hz;       /*!< Detected fundamental frequency in Hz (0.0 if unvoiced) */
    float   confidence;    /*!< Periodicity confidence [0.0 .. 1.0] (1.0 - CMNDF minimum) */
    float   rms;           /*!< Current window RMS amplitude [0.0 .. 1.0] */
    uint8_t midi_note;     /*!< Nearest MIDI note [0 .. 127] (0 if unvoiced) */
    float   cents_err;     /*!< Deviation from nearest MIDI note in cents [-50.0 .. +50.0] */
    bool    voiced;        /*!< True when signal exceeds gate_rms and passes YIN threshold */
} p4_pitch_result_t;

typedef struct {
    float             sample_rate;    /*!< Input audio sample rate (e.g., 48000.0f) */
    float             yin_threshold;  /*!< CMNDF absolute threshold [0.05 .. 0.35] (default 0.15) */
    float             gate_rms;       /*!< Minimum RMS to consider voiced [0.002 .. 0.1] (default 0.012) */
    float             min_hz;         /*!< Lower pitch bound in Hz (default 75.0f) */
    float             max_hz;         /*!< Upper pitch bound in Hz (default 1400.0f) */
    uint16_t          hop_samples;    /*!< Decimated samples between analyses (default 128 = 5.3 ms) */

    /* Internal decimation & analysis ring */
    float             lp_state;
    uint8_t           decim_toggle;
    uint16_t          wr;
    uint16_t          hop_cnt;
    float             ring[P4_YIN_BUF_LEN];
    float             cmndf[P4_YIN_MAX_TAU + 2];
    p4_pitch_result_t last;
} p4_pitch_detect_t;

/**
 * @brief Initialize a YIN pitch & MIDI note tracker (zero heap allocation).
 *
 * @param pd           Tracker instance (allocate statically, ~3.9 KB).
 * @param sample_rate  Input audio sample rate in Hz (44100 or 48000).
 */
void p4_pitch_detect_init(p4_pitch_detect_t *pd, float sample_rate);

/**
 * @brief Configure detection bounds and gating thresholds.
 *
 * @param pd             Tracker instance.
 * @param min_hz         Minimum fundamental frequency in Hz (clamped >= 75 Hz @ 48 kHz).
 * @param max_hz         Maximum fundamental frequency in Hz (clamped <= 1500 Hz).
 * @param yin_threshold  CMNDF periodicity threshold [0.05 .. 0.35] (lower = stricter).
 * @param gate_rms       Noise-gate RMS floor [0.001 .. 0.2] below which voiced=false.
 */
void p4_pitch_detect_config(p4_pitch_detect_t *pd, float min_hz, float max_hz,
                            float yin_threshold, float gate_rms);

/**
 * @brief Reset internal ring buffer and last detected pitch state.
 */
void p4_pitch_detect_reset(p4_pitch_detect_t *pd);

/**
 * @brief Push a mono float32 audio block into the tracker.
 *
 * @param pd      Tracker instance.
 * @param mono    Mono input audio samples [-1.0 .. +1.0].
 * @param frames  Number of input samples at sample_rate.
 * @return true when a new pitch analysis frame completed during this call.
 */
bool p4_pitch_detect_push(p4_pitch_detect_t *pd, const float *mono, size_t frames);

/**
 * @brief Copy the latest pitch detection result (freq_hz, midi_note, cents_err, confidence, voiced).
 */
void p4_pitch_detect_get(const p4_pitch_detect_t *pd, p4_pitch_result_t *out);

/**
 * @brief Convert a frequency in Hz to nearest MIDI note [0..127] and cents deviation [-50..+50].
 */
uint8_t p4_pitch_hz_to_midi(float freq_hz, float *out_cents_err);

#ifdef __cplusplus
}
#endif
