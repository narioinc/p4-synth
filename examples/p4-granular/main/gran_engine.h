#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_granular.h"
#include "p4synth/p4_ringbuf.h"
#include "p4synth/p4_sdcard.h"

#ifdef __cplusplus
extern "C" {
#endif

#define GRAN_NUM_BUILTIN_SRCS 8
#define GRAN_MAX_SD_WAVS      24

typedef enum {
    GRAN_PAGE_CLOUD = 0,
    GRAN_PAGE_GRAIN = 1,
    GRAN_PAGE_MOD   = 2,
    GRAN_PAGE_SRCFX = 3,
    GRAN_NUM_PAGES  = 4,
} gran_page_t;

typedef enum {
    GRAN_FLT_LP = 0,
    GRAN_FLT_BP = 1,
    GRAN_FLT_HP = 2,
} gran_flt_mode_t;

typedef enum {
    GRAN_LFO_SIN = 0,
    GRAN_LFO_TRI = 1,
    GRAN_LFO_SAW = 2,
    GRAN_LFO_SH  = 3,
} gran_lfo_wave_t;

typedef enum {
    GRAN_MOD_POS = 0,
    GRAN_MOD_SIZE,
    GRAN_MOD_DENS,
    GRAN_MOD_SPRAY,
    GRAN_MOD_PITCH,
    GRAN_MOD_CUTOFF,
    GRAN_MOD_REV,
    GRAN_MOD_TARGET_COUNT,
} gran_mod_target_t;

typedef enum {
    GRAN_REV_HALL = 0,
    GRAN_REV_SHIMMER = 1,
    GRAN_REV_CLOUD = 2,
} gran_rev_mode_t;

enum {
    /* Core Cloud */
    GCTRL_POS = 0,
    GCTRL_SIZE,
    GCTRL_DENSITY,
    GCTRL_SPRAY,
    GCTRL_PITCH,
    GCTRL_PITCH_JIT,
    GCTRL_TILT,
    GCTRL_REV_PROB,
    GCTRL_OCT_PROB,
    GCTRL_SPREAD,
    GCTRL_SCAN,
    GCTRL_SUB_MIX,
    /* Filter & ADSR */
    GCTRL_CUTOFF,
    GCTRL_RESO,
    GCTRL_ATTACK,
    GCTRL_DECAY,
    GCTRL_SUSTAIN,
    GCTRL_RELEASE,
    /* LFO 1 & 2 */
    GCTRL_LFO1_RATE,
    GCTRL_LFO1_DEPTH,
    GCTRL_LFO2_RATE,
    GCTRL_LFO2_DEPTH,
    /* FX & Master */
    GCTRL_CHORUS_MIX,
    GCTRL_DLY_TIME,
    GCTRL_DLY_FB,
    GCTRL_DLY_MIX,
    GCTRL_REV_SIZE,
    GCTRL_REV_MIX,
    GCTRL_VOLUME,
    GCTRL_GAIN,
    /* Toggles */
    GCTRL_HOLD,
    GCTRL_FREEZE,
};

typedef struct {
    gran_page_t      page;
    /* Granular params (0..1 normalized for UI) */
    float            pos;
    float            size;
    float            density;
    float            spray;
    float            pitch;        /* 0.5 = 0 st (-24..+24 st) */
    float            pitch_jit;    /* 0..12 st */
    float            tilt;         /* 0.05..0.95 */
    float            rev_prob;
    float            oct_prob;
    float            spread;
    float            scan;         /* 0.5 = 0 (-2..+2) */
    float            sub_mix;
    p4_grain_window_t window;
    p4_grain_scale_t  scale;
    bool             hold;
    bool             freeze;
    /* Filter & Env */
    gran_flt_mode_t  flt_mode;
    float            cutoff;
    float            reso;
    float            attack;
    float            decay;
    float            sustain;
    float            release;
    /* Modulators */
    gran_lfo_wave_t   lfo1_wave;
    gran_mod_target_t lfo1_target;
    float             lfo1_rate;
    float             lfo1_depth;
    gran_lfo_wave_t   lfo2_wave;
    gran_mod_target_t lfo2_target;
    float             lfo2_rate;
    float             lfo2_depth;
    /* Space FX */
    float            chorus_mix;
    float            dly_time;
    float            dly_fb;
    float            dly_mix;
    gran_rev_mode_t  rev_mode;
    float            rev_size;
    float            rev_mix;
    float            volume;
    float            gain;
    /* Sources */
    bool             src_is_sd;
    uint8_t          builtin_idx;
    uint8_t          sd_idx;
    uint8_t          num_sd_wavs;
    char             src_name[40];
    uint8_t          slice_idx;
    /* Telemetry & Visualizer */
    p4_granular_vis_t vis;
    char             toast[36];
    int              toast_ticks;
} gran_snapshot_t;

void gran_engine_init(uint32_t sample_rate);
void gran_engine_scan_sd(void);
void gran_engine_handle_ctrl(uint16_t id, float val);
void gran_engine_set_page(gran_page_t page);
void gran_engine_set_window(p4_grain_window_t win);
void gran_engine_set_scale(p4_grain_scale_t sc);
void gran_engine_set_flt_mode(gran_flt_mode_t m);
void gran_engine_set_rev_mode(gran_rev_mode_t m);
void gran_engine_set_lfo(int lfo_idx, gran_lfo_wave_t wave, gran_mod_target_t tgt);
void gran_engine_set_loop(float start_norm, float end_norm);
void gran_engine_select_builtin(uint8_t idx);
void gran_engine_select_sd_wav(uint8_t idx);
void gran_engine_step_slice(void);
void gran_engine_randomize(void);
void gran_engine_toast(const char *msg);
const char *gran_engine_get_builtin_name(uint8_t idx);
const char *gran_engine_get_sd_name(uint8_t idx);
void gran_engine_get_snapshot(gran_snapshot_t *out);

/* Core 1 hard-real-time audio callback */
void gran_engine_render(float *out_l, float *out_r, size_t nframes,
                        const p4_event_t *events, size_t num_events, void *ctx);

#ifdef __cplusplus
}
#endif
