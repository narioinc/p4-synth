#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define STRATA_DRUM_VOICES  16
#define STRATA_DRUM_STEPS   16
#define STRATA_DRUM_KITS    7

typedef struct {
    bool    playing;
    float   bpm;       /* 60.0 .. 180.0 */
    float   volume;    /* 0.0 .. 1.0 */
    float   swing;     /* 0.0 .. 0.45 */
    uint8_t kit;       /* 0..6 (matches the 7 guitar-synth categories) */
    bool    sync_kit;  /* true = auto-follow active guitar bank */
    uint8_t cur_step;  /* 0..15 live playhead */
    uint8_t steps[STRATA_DRUM_VOICES][STRATA_DRUM_STEPS]; /* 0=off, 1=on */
} strata_drums_state_t;

/** @brief Initialize the 16-voice x 7-kit procedural drum engine & 16x16 sequencer. */
void strata_drums_init(float sample_rate);

/** @brief Access live drum sequencer state (Core 0 reads/writes, Core 1 renders lock-free). */
strata_drums_state_t *strata_drums_state(void);

/** @brief Select kit [0..6] and optionally load its genre-matched 16-step starter groove. */
void strata_drums_select_kit(uint8_t kit_idx, bool load_preset_pattern);

/** @brief Load the factory 16-step groove for the currently selected kit. */
void strata_drums_load_preset(uint8_t kit_idx);

/** @brief Clear all 16x16 sequencer steps. */
void strata_drums_clear(void);

/** @brief Immediately audition/trigger one drum voice [0..15] at velocity [0..1]. */
void strata_drums_trigger(uint8_t voice, float vel);

/** @brief Get short display name for voice [0..15]. */
const char *strata_drums_voice_name(uint8_t voice);

/** @brief Get kit display name [0..6]. */
const char *strata_drums_kit_name(uint8_t kit_idx);

/**
 * @brief Advance the 16x16 sequencer sample-accurately and mix all active drum voices
 *        into out_l / out_r on Core 1 (hard-RT, zero malloc, idle voices = 0% CPU).
 */
void strata_drums_render_add(float *out_l, float *out_r, size_t nframes);

#ifdef __cplusplus
}
#endif
