#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define GSYNTH_NUM_ENGINES  56
#define GSYNTH_NUM_BANKS    7
#define GSYNTH_SCOPE_LEN    256

typedef enum {
    GSYNTH_BANK_ANALOG   = 0, /* 0..7   */
    GSYNTH_BANK_FILTER   = 1, /* 8..15  */
    GSYNTH_BANK_PITCH    = 2, /* 16..23 */
    GSYNTH_BANK_MODFX    = 3, /* 24..31 */
    GSYNTH_BANK_CHIPTUNE = 4, /* 32..39 */
    GSYNTH_BANK_AMBIENT  = 5, /* 40..47 */
    GSYNTH_BANK_INDUST   = 6, /* 48..55 */
} gsynth_bank_t;

typedef struct {
    const char   *name;
    const char   *short_desc;
    gsynth_bank_t bank;
    const char   *p_label[4];   /* Custom labels for touch knobs P1..P4 */
    float         p_def[4];     /* Musical default values [0..1] for P1..P4 */
    float         def_mix;      /* Default dry/wet mix [0..1] */
    float         def_dly_time; /* Default delay time [0..1] -> 40..1200 ms */
    float         def_dly_fb;   /* Default delay feedback [0..1] */
    float         def_dly_mix;  /* Default delay wet mix [0..1] */
    float         def_rev_size; /* Default reverb decay [0..1] */
    float         def_rev_damp; /* Default reverb damping [0..1] */
    float         def_rev_mix;  /* Default reverb wet mix [0..1] */
} gsynth_engine_meta_t;

typedef struct {
    /* Engine-specific parameters P1..P4 [0..1] */
    float p[4];
    /* Global preamp & mix [0..1] */
    float in_gain;   /* 0..1 -> 0.5x .. 4.0x */
    float gate;      /* 0..1 -> off .. -30 dB */
    float mix;       /* 0..1 -> Dry .. Wet */
    /* Global Studio Tape Delay [0..1] */
    float dly_time;  /* 40 .. 1200 ms */
    float dly_fb;    /* 0 .. 0.85 */
    float dly_mix;   /* 0 .. 0.75 */
    /* Global 4x4 Hadamard FDN Studio Reverb [0..1] */
    float rev_size;  /* 0.20 .. 0.94 */
    float rev_damp;  /* 0.05 .. 0.90 */
    float rev_mix;   /* 0 .. 0.80 */
    /* Live toggles */
    bool  bypass;
    bool  freeze;
} gsynth_params_t;

typedef struct {
    float dry_peak;
    float wet_peak;
    float env_level;
    float gate_open;
    float scope_dry[GSYNTH_SCOPE_LEN];
    float scope_wet[GSYNTH_SCOPE_LEN];
} gsynth_telemetry_t;

/** @brief Initialize the 32-engine Guitar Synth DSP (allocates PSRAM delay/reverb/grain buffers). */
bool gsynth_init(float sample_rate);

/** @brief Select active engine [0..31] and load its musical factory defaults. */
void gsynth_select_engine(uint8_t engine_idx);

/** @brief Get active engine index [0..31]. */
uint8_t gsynth_get_engine(void);

/** @brief Get metadata (name, bank, custom knob labels) for engine [0..31]. */
const gsynth_engine_meta_t *gsynth_get_meta(uint8_t engine_idx);

/** @brief Access mutable parameter block (Core 0 writes, Core 1 smooths lock-free). */
gsynth_params_t *gsynth_params(void);

/** @brief Process one stereo audio block on Core 1 (hard-RT, zero malloc). */
void gsynth_process_block(const float *in_l, const float *in_r,
                          float *out_l, float *out_r, size_t nframes);

/** @brief Snapshot live meters and oscilloscope waveforms for the 7" UI (Core 0). */
void gsynth_get_telemetry(gsynth_telemetry_t *out);

/** @brief Save full P4-STRATA rig (engine, knobs, SPACE, drums) to /sdcard/projects/strata_rig_<1..8>.p4patch (Core 0). */
bool gsynth_preset_save(uint8_t slot);

/** @brief Load full P4-STRATA rig from /sdcard/projects/strata_rig_<1..8>.p4patch (Core 0). */
bool gsynth_preset_load(uint8_t slot);

#ifdef __cplusplus
}
#endif
