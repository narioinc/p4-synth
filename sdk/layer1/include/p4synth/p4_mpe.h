#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_mpe.h
 * @brief MIDI Polyphonic Expression (MPE) Zone Manager & Per-Note Expression Router.
 *
 * Implements the MIDI Association MPE specification (Lower Zone ch 1 master +
 * ch 2..15 member channels, or Upper Zone ch 16 master + ch 15..2 member channels).
 * Tracks per-note Pitch Bend (±48 semitones default), Timbre/Slide (CC 74),
 * Pressure (Channel Aftertouch), and Release Velocity per voice for expressive
 * controllers (Roli Seaboard, LinnStrument, Osmose, Push 3).
 */

#define P4_MPE_MAX_VOICES 16

typedef struct {
    bool     active;
    uint8_t  channel;          /*!< MPE member channel [1 .. 14] (0-indexed) */
    uint8_t  note;             /*!< Base MIDI note [0 .. 127] */
    float    velocity;         /*!< Strike velocity [0.0 .. 1.0] */
    float    release_vel;      /*!< Lift / release velocity [0.0 .. 1.0] */
    float    pitch_bend_semi;  /*!< Per-note pitch bend in semitones (e.g., -48 .. +48) */
    float    slide;            /*!< Per-note Y-axis timbre (CC 74) normalized [0.0 .. 1.0] */
    float    pressure;         /*!< Per-note Z-axis pressure (Channel Pressure) [0.0 .. 1.0] */
    uint32_t age;
} p4_mpe_voice_t;

typedef enum {
    P4_MPE_EVT_NOTE_ON = 0,
    P4_MPE_EVT_NOTE_OFF,
    P4_MPE_EVT_EXPRESSION,     /*!< Pitch bend, slide (CC74), or pressure changed on voice */
} p4_mpe_evt_type_t;

typedef void (*p4_mpe_cb_t)(p4_mpe_evt_type_t type, uint8_t voice_idx,
                            const p4_mpe_voice_t *voice, void *user_ctx);

typedef struct {
    uint8_t        master_ch;        /*!< 0 for Lower Zone (ch 1), 15 for Upper Zone (ch 16) */
    uint8_t        member_lo;        /*!< First member channel (0-indexed, default 1) */
    uint8_t        member_hi;        /*!< Last member channel (0-indexed, default 15) */
    float          member_pb_range;  /*!< Member channel pitch-bend range in semitones (default 48.0f) */
    float          master_pb_range;  /*!< Master channel global pitch-bend range in semitones (default 2.0f) */
    float          master_pb_semi;   /*!< Current global pitch bend from master channel */
    float          master_slide;     /*!< Current global CC74 from master channel */
    float          master_pressure;  /*!< Current global pressure from master channel */
    bool           sustain_pedal;    /*!< Master CC64 sustain pedal state */
    p4_mpe_voice_t voices[P4_MPE_MAX_VOICES];
    uint32_t       age_counter;
    p4_mpe_cb_t    cb;
    void          *cb_ctx;
} p4_mpe_t;

/**
 * @brief Initialize MPE manager (Lower Zone: master=ch0, members=ch1..15, ±48 semitone PB).
 */
void p4_mpe_init(p4_mpe_t *mpe, float member_pb_semitones);

/**
 * @brief Configure MPE Lower or Upper zone bounds and pitch-bend ranges.
 */
void p4_mpe_configure_zone(p4_mpe_t *mpe, bool upper_zone, uint8_t member_count,
                           float member_pb_semi, float master_pb_semi);

/**
 * @brief Register callback invoked on every MPE voice note-on, note-off, or expression update.
 */
void p4_mpe_set_callback(p4_mpe_t *mpe, p4_mpe_cb_t cb, void *user_ctx);

/**
 * @brief Feed a raw 3-byte MIDI message (status, d1, d2) into the MPE router.
 */
void p4_mpe_process_midi(p4_mpe_t *mpe, uint8_t status, uint8_t d1, uint8_t d2);

/**
 * @brief Compute effective frequency in Hz for a voice (base note + member PB + master PB).
 */
float p4_mpe_voice_freq_hz(const p4_mpe_t *mpe, uint8_t voice_idx);

#ifdef __cplusplus
}
#endif
