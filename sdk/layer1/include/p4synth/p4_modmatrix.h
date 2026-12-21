#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

#define P4_MOD_MAX_SLOTS    16
#define P4_MOD_MAX_DESTS    16
#define P4_MPE_MAX_VOICES   16

typedef enum {
    P4_MOD_SRC_NONE = 0,
    P4_MOD_SRC_LFO1,
    P4_MOD_SRC_LFO2,
    P4_MOD_SRC_ENV1,
    P4_MOD_SRC_VELOCITY,
    P4_MOD_SRC_KEYTRACK,
    P4_MOD_SRC_MODWHEEL,
    P4_MOD_SRC_AFTERTOUCH,
    P4_MOD_SRC_TOUCH_X,
    P4_MOD_SRC_TOUCH_Y,
    P4_MOD_SRC_RANDOM_SH,
    P4_MOD_SRC_COUNT,
} p4_mod_src_t;

typedef struct {
    p4_mod_src_t src;
    uint8_t      dst_id;  /* 0 .. P4_MOD_MAX_DESTS - 1 */
    float        depth;   /* Bipolar -1.0 .. +1.0 */
    bool         enabled;
} p4_mod_slot_t;

typedef struct {
    float         src_val[P4_MOD_SRC_COUNT];
    float         dst_offset[P4_MOD_MAX_DESTS];
    p4_mod_slot_t slots[P4_MOD_MAX_SLOTS];
} p4_mod_matrix_t;

void  p4_mod_init(p4_mod_matrix_t *m);
void  p4_mod_set_slot(p4_mod_matrix_t *m, uint8_t slot_idx, p4_mod_src_t src, uint8_t dst_id, float depth);
void  p4_mod_set_source(p4_mod_matrix_t *m, p4_mod_src_t src, float value);
void  p4_mod_process(p4_mod_matrix_t *m);
float p4_mod_get_dest(const p4_mod_matrix_t *m, uint8_t dst_id, float base_val);

/* ============================================================================
 * MPE (MIDI Polyphonic Expression) Voice Allocator
 * ============================================================================ */
typedef struct {
    bool     active;
    bool     gate;
    uint8_t  channel;     /* Per-note MPE member channel (1..15) */
    uint8_t  note;
    float    velocity;
    float    pitch_bend;  /* Per-note bend (-1..+1, scaled by bend_range_semi) */
    float    slide;       /* Per-note CC 74 (0..1) */
    float    pressure;    /* Per-note Channel Pressure / Poly Aftertouch (0..1) */
    uint32_t age;
} p4_mpe_voice_t;

typedef struct {
    p4_mpe_voice_t voices[P4_MPE_MAX_VOICES];
    uint8_t        num_voices;
    float          bend_range_semi; /* Default 48.0 semitones per MPE spec */
    uint32_t       age_counter;
} p4_mpe_alloc_t;

void  p4_mpe_init(p4_mpe_alloc_t *a, uint8_t num_voices, float bend_range_semi);
int   p4_mpe_handle_event(p4_mpe_alloc_t *a, const p4_event_t *ev);
float p4_mpe_voice_freq_hz(const p4_mpe_alloc_t *a, uint8_t voice_idx);

#ifdef __cplusplus
}
#endif
