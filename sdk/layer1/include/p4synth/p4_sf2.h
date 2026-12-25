#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_sf2.h
 * @brief SoundFont 2 (.sf2) & Multisample Keyzone Loader / Polyphonic Player.
 *
 * Parses standard RIFF/sfbk SoundFont 2 files from SD card directly into ESP32-P4
 * PSRAM (int16_t PCM sample pool + key/velocity zone table + loop points), enabling
 * realistic multi-sampled pianos, strings, organs, and drum kits with 4-point
 * cubic Hermite interpolation and per-voice ADSR envelopes.
 */

#define P4_SF2_MAX_ZONES   128
#define P4_SF2_MAX_VOICES  16

typedef struct {
    char     name[24];
    uint32_t start;          /*!< Sample start offset in PSRAM pool (frames) */
    uint32_t end;            /*!< Sample end offset (frames) */
    uint32_t loop_start;     /*!< Loop start offset (frames) */
    uint32_t loop_end;       /*!< Loop end offset (frames) */
    uint32_t sample_rate;    /*!< Native sample rate of recorded waveform (Hz) */
    uint8_t  root_key;       /*!< Original MIDI pitch [0 .. 127] */
    int8_t   pitch_corr;     /*!< Fine tuning correction in cents [-50 .. +50] */
    uint8_t  key_lo;         /*!< Lowest MIDI note that triggers this zone */
    uint8_t  key_hi;         /*!< Highest MIDI note that triggers this zone */
    uint8_t  vel_lo;         /*!< Lowest MIDI velocity [0 .. 127] */
    uint8_t  vel_hi;         /*!< Highest MIDI velocity [0 .. 127] */
    bool     loop_enable;    /*!< True when sample sustains via loop_start..loop_end */
    float    gain;           /*!< Linear zone gain trim */
} p4_sf2_zone_t;

typedef struct {
    bool     active;
    bool     releasing;
    uint8_t  note;
    uint16_t zone_idx;
    double   pos;            /*!< Fractional sample position in PSRAM pool */
    double   inc;            /*!< Playback stride (zone_sr / out_sr * 2^((note-root)/12)) */
    float    env;            /*!< Current amplitude envelope [0.0 .. 1.0] */
    float    env_att_inc;
    float    env_rel_dec;
    float    gain_l;
    float    gain_r;
    uint32_t age;            /*!< Monotonic voice age for oldest-voice stealing */
} p4_sf2_voice_t;

typedef struct {
    int16_t       *smpl_pool;    /*!< PSRAM int16_t PCM pool loaded from SF2 smpl chunk */
    uint32_t       smpl_frames;  /*!< Total frames in smpl_pool */
    p4_sf2_zone_t  zones[P4_SF2_MAX_ZONES];
    uint16_t       num_zones;
    p4_sf2_voice_t voices[P4_SF2_MAX_VOICES];
    float          sample_rate;  /*!< Output audio sample rate (Hz) */
    float          attack_s;     /*!< Global attack time override (seconds) */
    float          release_s;    /*!< Global release time override (seconds) */
    uint32_t       age_counter;
} p4_sf2_player_t;

/**
 * @brief Initialize an empty SoundFont / multisample player.
 */
void p4_sf2_init(p4_sf2_player_t *sf, float sample_rate);

/**
 * @brief Free PSRAM sample pool owned by the player.
 */
void p4_sf2_free(p4_sf2_player_t *sf);

/**
 * @brief Load a SoundFont 2 (.sf2) file from SD card / VFS into PSRAM.
 *
 * Parses the RIFF `sfbk` container (`sdta/smpl` + `pdta/shdr`) and automatically
 * populates non-overlapping key zones across the keyboard. Caps sample pool at
 * max_pool_bytes to safeguard PSRAM headroom.
 *
 * @param sf              Player instance.
 * @param path            Filesystem path (e.g., "/sdcard/sf2/grand_piano.sf2").
 * @param max_pool_bytes  Maximum PSRAM bytes to allocate for PCM data (e.g., 8*1024*1024).
 * @return ESP_OK on success, ESP_ERR_NOT_FOUND / ESP_ERR_INVALID_ARG / ESP_ERR_NO_MEM on error.
 */
esp_err_t p4_sf2_load_file(p4_sf2_player_t *sf, const char *path, size_t max_pool_bytes);

/**
 * @brief Manually register a custom key/velocity zone pointing into an already-loaded pool.
 */
esp_err_t p4_sf2_add_zone(p4_sf2_player_t *sf, const p4_sf2_zone_t *zone);

/**
 * @brief Trigger a note (selects all matching key/velocity zones, steals oldest voice if full).
 */
void p4_sf2_note_on(p4_sf2_player_t *sf, uint8_t midi_note, uint8_t velocity);

/**
 * @brief Release all active voices matching midi_note.
 */
void p4_sf2_note_off(p4_sf2_player_t *sf, uint8_t midi_note);

/**
 * @brief Immediately silence all voices (MIDI panic / all-notes-off).
 */
void p4_sf2_all_notes_off(p4_sf2_player_t *sf);

/**
 * @brief Render all active multisample voices with 4-point Hermite interpolation (adds into out_l/out_r).
 */
void p4_sf2_render_add(p4_sf2_player_t *sf, float *out_l, float *out_r, uint32_t frames);

#ifdef __cplusplus
}
#endif
