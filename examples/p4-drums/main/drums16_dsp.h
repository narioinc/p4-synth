#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_velocity.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file drums16_dsp.h
 * @brief 16-Voice Zero-Sample Analog / FM Drum Synthesizer for P4-DRUMS (Core 1 RT-Safe).
 *
 * Mapped 1:1 to 16 velocity-sensitive pads (GM MIDI Notes 36..51, M-VAVE SMC-PAD,
 * Akai MPK Mini Mk4 Bank A+B, Akai MPD218, and native 7" 4x4 touchscreen pads).
 */

#define DRUMS16_COUNT    16
#define DRUMS16_NUM_KITS 8

typedef enum {
    DRUM16_BD808 = 0,   /* Pad 0  (Note 36): Deep 808 Sub Kick */
    DRUM16_BD909,       /* Pad 1  (Note 37): Punchy 909 Kick */
    DRUM16_SNARE,       /* Pad 2  (Note 38): Analog Dual-Mode Snare */
    DRUM16_CLAP,        /* Pad 3  (Note 39): 808 Multi-Burst Handclap */
    DRUM16_RIM,         /* Pad 4  (Note 40): Resonant Rimshot */
    DRUM16_SNAP,        /* Pad 5  (Note 41): Finger Snap */
    DRUM16_CHH,         /* Pad 6  (Note 42): Closed Metallic Hi-Hat (chokes OHH) */
    DRUM16_PEDHH,       /* Pad 7  (Note 43): Pedal Chick Hi-Hat (chokes OHH) */
    DRUM16_OHH,         /* Pad 8  (Note 44): Open Metallic Hi-Hat */
    DRUM16_LTOM,        /* Pad 9  (Note 45): Low Analog Tom */
    DRUM16_MTOM,        /* Pad 10 (Note 46): Mid Analog Tom */
    DRUM16_HTOM,        /* Pad 11 (Note 47): High Analog Tom */
    DRUM16_COWBELL,     /* Pad 12 (Note 48): 808 Dual-Square Cowbell */
    DRUM16_CLAVE,       /* Pad 13 (Note 49): Resonant Wood Clave */
    DRUM16_SHAKER,      /* Pad 14 (Note 50): Dual-Pulse Shaker / Maraca */
    DRUM16_CRASH,       /* Pad 15 (Note 51): Metallic Crash / Ride Cymbal */
} drums16_id_t;

typedef struct {
    const char *short_name; /* 5-char pad label */
    const char *full_name;  /* Full UI name */
    uint8_t     gm_note;    /* Default MIDI note (36..51) */
    float       def_tune;
    float       def_decay;
    float       def_tone;
    float       def_level;
    float       def_pan;    /* -1.0 (L) .. +1.0 (R) */
} drums16_info_t;

typedef struct {
    bool     active;
    bool     muted;
    float    phase;
    float    phase2;
    float    env;
    float    env2;
    float    pitch_env;
    float    vel;
    float    vel_tone;      /* Per-hit velocity-tracked effective tone 0..1 */
    float    tune;          /* 0..1 */
    float    decay;         /* 0..1 */
    float    tone;          /* 0..1 */
    float    level;         /* 0..1 */
    float    pan;           /* -1..+1 */
    float    hp_z1;
    float    bp_z1;
    float    bp_z2;
    float    lp_z1;
    float    meter;         /* UI activity meter 0..1 */
    uint32_t sample_cnt;
} drums16_voice_t;

typedef struct {
    float           sr;
    float           inv_sr;
    uint32_t        rng;
    float           hat_ph[6];
    float           crash_ph[6];
    float            drive;       /* 0..1 master punch/saturation */
    float            metal_ratio; /* Per-kit metallic oscillator pitch multiplier */
    float            grit;        /* Per-kit voice saturation/character (0.7..1.6) */
    uint8_t          kit_idx;     /* Active drum kit preset (0..DRUMS16_NUM_KITS-1) */
    p4_vel_tracker_t vel_track;   /* Layer 1 velocity tracking curve, depth & timbre mod */
    drums16_voice_t  voices[DRUMS16_COUNT];
} drums16_kit_t;

const drums16_info_t *drums16_get_info(uint8_t id);
const char *drums16_get_kit_name(uint8_t kit_idx);
void drums16_load_kit(drums16_kit_t *kit, uint8_t kit_idx);
void drums16_init(drums16_kit_t *kit, float sample_rate);
void drums16_reset_voice_defaults(drums16_kit_t *kit, uint8_t id);
void drums16_trigger(drums16_kit_t *kit, uint8_t id, float vel01);
void drums16_process_block(drums16_kit_t *kit, float *out_l, float *out_r, size_t n);

#ifdef __cplusplus
}
#endif
