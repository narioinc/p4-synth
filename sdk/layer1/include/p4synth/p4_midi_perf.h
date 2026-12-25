#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_midi_perf.h
 * @brief MIDI Performance Engine: Scale Quantizer, Chord Generator, Arp/Latch & 24-PPQN Clock.
 *
 * Transforms live keyboard notes into quantized scales, multi-note chords, and
 * latched multi-octave arpeggios, while driving 24-PPQN MIDI Clock Out and 4-lane
 * 16th-note parameter automation.
 */

typedef enum {
    P4_SCALE_CHROMATIC = 0,
    P4_SCALE_MAJOR,
    P4_SCALE_MINOR,
    P4_SCALE_DORIAN,
    P4_SCALE_PHRYGIAN,
    P4_SCALE_PENT_MAJOR,
    P4_SCALE_PENT_MINOR,
    P4_SCALE_BLUES,
    P4_SCALE_COUNT,
} p4_scale_type_t;

typedef enum {
    P4_CHORD_OFF = 0,
    P4_CHORD_POWER5,
    P4_CHORD_MAJOR,
    P4_CHORD_MINOR,
    P4_CHORD_MAJ7,
    P4_CHORD_MIN7,
    P4_CHORD_SUS2,
    P4_CHORD_SUS4,
    P4_CHORD_COUNT,
} p4_chord_type_t;

typedef enum {
    P4_ARP_OFF = 0,
    P4_ARP_UP,
    P4_ARP_DOWN,
    P4_ARP_UPDOWN,
    P4_ARP_RANDOM,
} p4_arp_mode_t;

#define P4_PERF_MAX_HELD   16
#define P4_AUTO_MAX_LANES   4
#define P4_AUTO_STEPS      64 /* 4 bars @ 16th-note resolution */

typedef struct {
    bool     active;
    uint16_t ctrl_id;
    float    values[P4_AUTO_STEPS];
    bool     written[P4_AUTO_STEPS];
} p4_auto_lane_t;

typedef void (*p4_perf_note_out_cb_t)(bool note_on, uint8_t ch, uint8_t note, float vel, void *ctx);

typedef struct {
    /* Scale & Chord */
    p4_scale_type_t scale;
    uint8_t         root_note;     /* 0=C .. 11=B */
    p4_chord_type_t chord;

    /* Arpeggiator & Latch */
    p4_arp_mode_t   arp_mode;
    bool            latch;
    uint8_t         arp_octaves;   /* 1..3 */
    uint8_t         held_notes[P4_PERF_MAX_HELD];
    uint8_t         held_count;
    uint8_t         physical_down; /* Number of keys physically held */
    int8_t          arp_idx;
    int8_t          arp_dir;
    uint8_t         arp_oct;
    int16_t         last_arp_note;

    /* Master Clock & 24-PPQN MIDI Clock Out */
    float           bpm;           /* 40..240 BPM */
    bool            send_midi_clock;
    uint64_t        last_tick_us;
    uint32_t        ppqn_count;
    uint32_t        step_index;    /* 0..P4_AUTO_STEPS-1 */

    /* 4-Lane Parameter Automation */
    bool            auto_rec;
    bool            auto_play;
    p4_auto_lane_t  lanes[P4_AUTO_MAX_LANES];

    /* Output callback (defaults to p4_audio_post_event if NULL) */
    p4_perf_note_out_cb_t note_cb;
    void                 *note_ctx;
    uint32_t              rng;
} p4_midi_perf_t;

/** @brief Initialize MIDI performance engine at bpm; if note_cb is NULL, forwards directly to p4_audio. */
void    p4_perf_init(p4_midi_perf_t *p, float bpm, p4_perf_note_out_cb_t note_cb, void *ctx);
/** @brief Snap midi_note to the nearest degree in the active scale and root_note. */
uint8_t p4_perf_quantize_note(const p4_midi_perf_t *p, uint8_t midi_note);
/** @brief Select active scale preset and tonic root_note (0=C .. 11=B). */
void    p4_perf_set_scale(p4_midi_perf_t *p, p4_scale_type_t scale, uint8_t root_note);
/** @brief Select single-finger chord voicing mode (P4_CHORD_OFF disables). */
void    p4_perf_set_chord(p4_midi_perf_t *p, p4_chord_type_t chord);
/** @brief Configure arpeggiator direction mode, hold/latch flag, and octave span [1..3]. */
void    p4_perf_set_arp(p4_midi_perf_t *p, p4_arp_mode_t mode, bool latch, uint8_t octaves);
/** @brief Set master BPM [40..240] and toggle 24-PPQN USB-MIDI Clock broadcast. */
void    p4_perf_set_bpm(p4_midi_perf_t *p, float bpm, bool send_usb_clock);

/**
 * @brief Feed incoming Note On/Off into the Scale/Chord/Arp/Latch engine.
 */
void    p4_perf_handle_note(p4_midi_perf_t *p, bool note_on, uint8_t ch, uint8_t note, float vel);

/**
 * @brief Record a knob/CC movement into the automation lanes (when auto_rec == true).
 */
void    p4_perf_record_ctrl(p4_midi_perf_t *p, uint16_t ctrl_id, float value);
void    p4_perf_auto_clear(p4_midi_perf_t *p);

/**
 * @brief Call periodically on Core 0 (e.g. every 2-5 ms) to drive 24-PPQN MIDI Clock Out,
 *        Arpeggiator steps, and 16th-note Parameter Automation playback.
 */
void    p4_perf_tick(p4_midi_perf_t *p, uint64_t now_us);

#ifdef __cplusplus
}
#endif
