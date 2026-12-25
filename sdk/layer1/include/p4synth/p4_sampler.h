#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sampler.h
 * @brief Multi-Zone PSRAM Keygroup Sampler & SFZ Instrument Loader.
 *
 * Supports up to 32 key/velocity zones (float32 or compact int16_t in PSRAM),
 * 12 polyphonic voices, sustain loops, and 4-point cubic Hermite interpolation.
 */

#define P4_SAMPLER_MAX_ZONES   32
#define P4_SAMPLER_MAX_VOICES  12

/**
 * @brief One keygroup / velocity zone in a multi-sampled instrument (PSRAM-backed).
 */
typedef struct {
    float   *pcm;          /*!< Optional mono float32 sample buffer in PSRAM */
    int16_t *pcm16;        /*!< Compact mono int16_t sample buffer in PSRAM (50% RAM/bus cost!) */
    uint32_t num_frames;   /*!< Total sample frames */
    uint32_t sample_rate;  /*!< Native sample rate of this sample (e.g. 48000) */
    uint8_t  root_note;    /*!< Unity-pitch MIDI note (0..127) */
    uint8_t  lo_note;      /*!< Lowest MIDI note covered by this zone */
    uint8_t  hi_note;      /*!< Highest MIDI note covered by this zone */
    uint8_t  lo_vel;       /*!< Lowest MIDI velocity (0..127) */
    uint8_t  hi_vel;       /*!< Highest MIDI velocity (0..127) */
    bool     loop_enable;  /*!< Enable sustain loop between loop_start..loop_end */
    uint32_t loop_start;
    uint32_t loop_end;
    float    gain;         /*!< Per-zone linear gain trim (default 1.0) */
    bool     owns_mem;     /*!< True if p4_sampler_free() should free pcm */
} p4_sample_zone_t;

typedef struct {
    bool     active;
    bool     gate;
    uint8_t  note;
    uint8_t  zone_idx;
    float    vel;
    double   pos;
    double   inc;
    float    env;
    float    atk_inc;
    float    rel_mul;
    uint32_t age;
} p4_sampler_voice_t;

typedef struct {
    float              sr;
    p4_sample_zone_t   zones[P4_SAMPLER_MAX_ZONES];
    uint8_t            num_zones;
    p4_sampler_voice_t voices[P4_SAMPLER_MAX_VOICES];
    uint32_t           age_counter;
    float              attack_ms;
    float              release_ms;
} p4_sampler_t;

/**
 * @brief Initialize a multi-zone PSRAM sampler.
 */
void p4_sampler_init(p4_sampler_t *s, float sample_rate);

/**
 * @brief Free all PSRAM buffers owned by the sampler's zones.
 */
void p4_sampler_free(p4_sampler_t *s);

/**
 * @brief Generate a built-in 4-zone Electric Piano (Rhodes) multi-sample instrument in PSRAM
 *        so synths have an immediately playable multi-sampled instrument even without an SD card.
 */
bool p4_sampler_load_builtin_epiano(p4_sampler_t *s);

/**
 * @brief Register a custom PCM zone (key range, velocity range, loop points).
 */
int  p4_sampler_add_zone(p4_sampler_t *s, const p4_sample_zone_t *zone);

/**
 * @brief Load a simplified .sfz instrument definition (and its referenced .wav files) from microSD
 *        into PSRAM (supports <region>, sample=, lokey=, hikey=, pitch_keycenter=, lovel=, hivel=,
 *        loop_mode=, loop_start=, loop_end=).
 * @return Number of zones loaded (>= 0).
 */
int  p4_sampler_load_sfz(p4_sampler_t *s, const char *sfz_path);

/**
 * @brief Set global sampler amplitude envelope attack/release times (ms).
 */
void p4_sampler_set_env(p4_sampler_t *s, float attack_ms, float release_ms);

/**
 * @brief Trigger a note (selects best matching key+velocity zone, steals oldest voice if full).
 */
void p4_sampler_note_on(p4_sampler_t *s, uint8_t midi_note, float vel01);

/**
 * @brief Release a playing note.
 */
void p4_sampler_note_off(p4_sampler_t *s, uint8_t midi_note);

/**
 * @brief Render a block using 4-point cubic Hermite interpolation (Core 1 safe, zero alloc).
 *        Adds output into out_l / out_r.
 */
void p4_sampler_process_block(p4_sampler_t *s, float *out_l, float *out_r, size_t n);

#ifdef __cplusplus
}
#endif
