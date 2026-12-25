#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_tuning.h
 * @brief Microtonal Tuning Tables, Scala (.scl) Loader & Analog VCO Thermal Drift.
 *
 * Maps MIDI notes + pitch bend to Hz across 12-TET, Just Intonation, Pythagorean,
 * 22-Shruti, 24-TET Maqam, Bohlen-Pierce, or arbitrary microSD `.scl` files.
 */

#define P4_TUNING_MAX_DEGREES 32

typedef enum {
    P4_TUNE_12TET = 0,       /*!< Standard 12-tone equal temperament */
    P4_TUNE_JUST_5LIMIT,     /*!< Pure 5-limit Just Intonation */
    P4_TUNE_PYTHAGOREAN,     /*!< Pure 3:2 fifths Pythagorean tuning */
    P4_TUNE_SHRUTI_22,       /*!< Classical 22-Shruti Indian Raga microtonal scale */
    P4_TUNE_MAQAM_24,        /*!< 24-TET Arabic quarter-tone Maqam grid */
    P4_TUNE_BOHLEN_PIERCE,   /*!< 13-step Bohlen-Pierce tritave (3:1) scale */
    P4_TUNE_COUNT
} p4_tuning_preset_t;

typedef struct {
    char     name[48];
    uint8_t  num_degrees;
    float    cents[P4_TUNING_MAX_DEGREES]; /*!< Cents relative to degree 0; last element = period (e.g. 1200.0) */
    uint8_t  base_midi_note;               /*!< Reference MIDI note (default 69 = A4) */
    float    base_freq_hz;                 /*!< Reference frequency in Hz (default 440.0) */
    float    drift_cents;                  /*!< Per-voice analog VCO thermal drift depth in cents (0..25) */
    float    voice_drift_phase[16];
} p4_tuning_t;

/**
 * @brief Initialize a microtonal tuning table (defaults to 12-TET, A4 = 440 Hz).
 */
void  p4_tuning_init(p4_tuning_t *t);

/**
 * @brief Load one of the built-in historical / world / microtonal tuning presets.
 */
void  p4_tuning_load_preset(p4_tuning_t *t, p4_tuning_preset_t preset);

/**
 * @brief Parse a standard Scala (.scl) microtonal scale file from microSD
 *        (supports both cent decimals like "100.0" and rational ratios like "3/2").
 */
bool  p4_tuning_load_scl(p4_tuning_t *t, const char *scl_path);

/**
 * @brief Configure per-voice analog VCO thermal drift & component slop (in cents, 0..25).
 */
void  p4_tuning_set_drift(p4_tuning_t *t, float drift_cents);

/**
 * @brief Advance slow organic VCO drift oscillators (call once per audio block on Core 1).
 */
void  p4_tuning_tick_drift(p4_tuning_t *t, float block_sec);

/**
 * @brief Convert a MIDI note + pitch bend (in semitones) + voice index into Hz using the active tuning table.
 */
float p4_tuning_note_to_hz(const p4_tuning_t *t, uint8_t midi_note, float bend_semi, uint8_t voice_idx);

#ifdef __cplusplus
}
#endif
