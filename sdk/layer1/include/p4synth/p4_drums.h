#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_drums.h
 * @brief Zero-Sample 8-Voice Analog 808/909 Drum Synthesizer.
 *
 * Synthesizes Kick, Snare, Clap, Closed/Open 6-oscillator metallic Hi-Hats
 * (with automatic choke), Tom, Rimshot, and Cowbell purely in Core 1 DSP.
 */

typedef enum {
    P4_DRUM_KICK = 0,     /*!< GM Note 36: Analog 808/909 pitch-swept sub kick */
    P4_DRUM_SNARE,        /*!< GM Note 38: Dual-mode body + bandpassed snare snap */
    P4_DRUM_CLAP,         /*!< GM Note 39: 808 multi-burst filtered handclap */
    P4_DRUM_CHH,          /*!< GM Note 42: Closed metallic 6-oscillator hi-hat (chokes OHH) */
    P4_DRUM_OHH,          /*!< GM Note 46: Open metallic 6-oscillator hi-hat */
    P4_DRUM_TOM,          /*!< GM Note 45: Pitch-swept analog tom */
    P4_DRUM_RIM,          /*!< GM Note 37: Resonant woodblock/rimshot click */
    P4_DRUM_COWBELL,      /*!< GM Note 56: Classic 808 540/800 Hz square cowbell */
    P4_DRUM_COUNT
} p4_drum_id_t;

typedef struct {
    bool     active;
    float    phase;
    float    phase2;
    float    env;
    float    pitch_env;
    float    vel;
    float    tune;        /*!< Normalized 0..1 */
    float    decay;       /*!< Normalized 0..1 */
    float    tone;        /*!< Normalized 0..1 */
    float    hp_z1;
    float    bp_z1;
    float    bp_z2;
    uint32_t sample_cnt;
} p4_drum_voice_t;

typedef struct {
    float           sr;
    uint32_t        rng;
    float           hat_ph[6];
    p4_drum_voice_t voices[P4_DRUM_COUNT];
} p4_drum_kit_t;

/**
 * @brief Initialize the zero-sample 8-voice Analog 808/909 Drum Machine.
 */
void p4_drums_init(p4_drum_kit_t *dk, float sample_rate);

/**
 * @brief Trigger a drum voice (0..P4_DRUM_COUNT-1) with velocity (0..1).
 *        Closed hi-hat automatically chokes an active open hi-hat.
 */
void p4_drums_trigger(p4_drum_kit_t *dk, p4_drum_id_t id, float vel01);

/**
 * @brief Trigger via General MIDI drum note (36=Kick, 37=Rim, 38=Snare, 39=Clap, 42=CHH, 45=Tom, 46=OHH, 56=Cowbell).
 * @return true if the MIDI note mapped to a drum voice.
 */
bool p4_drums_trigger_midi(p4_drum_kit_t *dk, uint8_t midi_note, float vel01);

/**
 * @brief Tune a specific drum voice's pitch, decay, and tone (all normalized 0..1).
 */
void p4_drums_set_params(p4_drum_kit_t *dk, p4_drum_id_t id, float tune, float decay, float tone);

/**
 * @brief Render all active drum voices into stereo out_l / out_r (additive, Core 1 safe).
 */
void p4_drums_process_block(p4_drum_kit_t *dk, float *out_l, float *out_r, size_t n);

#ifdef __cplusplus
}
#endif
