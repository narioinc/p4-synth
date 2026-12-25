#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NOVA_NUM_VOICES   16
#define NOVA_WT_LEN       1024

/* Track 0 (VA-POLY) Oscillator Engine Modes */
typedef enum {
    NOVA_VA_DUAL_SAW_SUB = 0, /* Dual detuned saw + sub */
    NOVA_VA_UNISON_3SAW  = 1, /* Fat 3-osc unison saw */
    NOVA_VA_PWM_SUB      = 2, /* Lush pulse/square + sub */
    NOVA_VA_ACID_DRIVE   = 3, /* Aggressive overdriven saw */
    NOVA_VA_WARM_BRASS   = 4, /* Warm detuned poly brass/strings */
    NOVA_VA_PURE_SUB     = 5, /* Sub-heavy punch */
} nova_va_mode_t;

typedef struct {
    const char    *name;
    nova_va_mode_t mode;
    float          sub_lvl;
    float          detune_mul;
    float          drive;
    float          shape, timbre, cutoff, reso;
    float          attack, decay, sustain, release;
} nova_va_preset_t;

/* Track 1 (FM-4OP) Synth Voices */
typedef enum {
    NOVA_FM_ALGO_STACK    = 0, /* Op2 -> Op1 -> Op0 (bell, bass, brass) */
    NOVA_FM_ALGO_PARALLEL = 1, /* (Op1->Op0) + (Op2->Op3) (organ, piano, choir) */
    NOVA_FM_ALGO_METALLIC = 2, /* High-feedback inharmonic stack */
} nova_fm_algo_t;

typedef struct {
    const char    *name;
    nova_fm_algo_t algo;
    float          r1;         /* Modulator 1 frequency ratio */
    float          r2;         /* Modulator 2 frequency ratio */
    float          fb;         /* Self-feedback depth (0..1.2) */
    float          mod_decay;  /* Per-sample modulator envelope decay (0.9990..0.99998) */
    float          shape, timbre, cutoff, reso;
    float          attack, decay, sustain, release;
} nova_fm_preset_t;

/* Track 2 (WAVETABLE / KEYS / SAMPLER) Iconic Digital & Hybrid Voices */
typedef struct {
    const char *name;
    uint8_t     wt_kind;       /* 0..14 = distinct harmonic/formant wavetable, 15 = microSD WAV */
    float       shape, timbre, cutoff, reso;
    float       attack, decay, sustain, release;
} nova_wt_preset_t;

/* Track 3 (DRUMS) Iconic Drum Machine Kits */
typedef struct {
    const char *name;
    float       kick_f0;       /* Base kick pitch (Hz) */
    float       kick_sweep;    /* Pitch envelope sweep (Hz) */
    float       kick_decay;    /* Amp decay factor */
    float       kick_drive;    /* Saturation / punch */
    float       snare_f0;      /* Snare body tone (Hz) */
    float       snare_snap;    /* Noise-to-body ratio */
    float       snare_decay;   /* Snare decay */
    float       hat_ch_decay;  /* Closed hat decay */
    float       hat_oh_decay;  /* Open hat decay */
    float       tom_f0;        /* Tom fundamental (Hz) */
    bool        use_sd_kit;    /* true = use microSD drums WAV kit if present */
} nova_drum_kit_t;

extern const nova_va_preset_t  g_nova_va_presets[NOVA_NUM_VOICES];
extern const nova_fm_preset_t  g_nova_fm_presets[NOVA_NUM_VOICES];
extern const nova_wt_preset_t  g_nova_wt_presets[NOVA_NUM_VOICES];
extern const nova_drum_kit_t   g_nova_drum_kits[NOVA_NUM_VOICES];

/**
 * @brief Return the human-readable voice name for any track (0..3) and voice index (0..15).
 */
const char *nova_preset_get_name(uint8_t track, uint8_t voice_idx);

/**
 * @brief Generate a 1024-sample single-cycle wavetable for Track 2 built-in voice kind (0..14).
 */
void nova_preset_synth_wavetable(uint8_t wt_kind, float *dst, int len);

#ifdef __cplusplus
}
#endif
