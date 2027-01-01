#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NOVA_FX_NUM_SLOTS   6
#define NOVA_FX_NUM_TYPES   8
#define NOVA_FX_NUM_PARAMS  4

typedef enum {
    NOVA_FX_SLOT_FILTER = 0, /* 1) Filter / Pitch */
    NOVA_FX_SLOT_DYN    = 1, /* 2) Dynamics */
    NOVA_FX_SLOT_GAIN   = 2, /* 3) Gain (Overdrive / Distortion / Fuzz) */
    NOVA_FX_SLOT_MOD    = 3, /* 4) Modulation (Chorus / Flanger / Phaser / RingMod...) */
    NOVA_FX_SLOT_DELAY  = 4, /* 5) Delay (Ping-Pong / Tape / Dub / Reverse...) */
    NOVA_FX_SLOT_REVERB = 5, /* 6) Reverb (Hall / Shimmer / Cloud / Blackhole...) */
} nova_fx_slot_id_t;

typedef struct {
    bool    enabled;
    uint8_t type;                     /* 0..7 */
    float   p[NOVA_FX_NUM_PARAMS];    /* 0.0 .. 1.0 mapped to ENC 1..4 */
} nova_fx_slot_state_t;

typedef struct {
    uint8_t              selected_slot; /* 0..5 */
    nova_fx_slot_state_t slots[NOVA_FX_NUM_SLOTS];
} nova_fx_rack_snapshot_t;

typedef struct {
    const char *slot_short;
    const char *slot_title;
    const char *type_names[NOVA_FX_NUM_TYPES];
    const char *param_names[NOVA_FX_NUM_TYPES][NOVA_FX_NUM_PARAMS];
} nova_fx_slot_meta_t;

void nova_fx_rack_init(uint32_t sample_rate);
void nova_fx_rack_get_snapshot(nova_fx_rack_snapshot_t *out);
const nova_fx_slot_meta_t *nova_fx_rack_get_meta(uint8_t slot);

void nova_fx_rack_select_slot(uint8_t slot);
void nova_fx_rack_step_slot(int delta);
void nova_fx_rack_toggle_slot(uint8_t slot);
void nova_fx_rack_set_enabled(uint8_t slot, bool enabled);
void nova_fx_rack_set_type(uint8_t slot, uint8_t type);
void nova_fx_rack_step_type(uint8_t slot, int delta);
void nova_fx_rack_set_param(uint8_t slot, uint8_t param_idx, float val);
void nova_fx_rack_step_param(uint8_t slot, uint8_t param_idx, float delta);

void nova_fx_rack_format_param(uint8_t slot, uint8_t type, uint8_t param_idx,
                               float val, char *buf, size_t buf_sz);

/* Core 1 hard-real-time stereo block processor */
void nova_fx_rack_process(float *left, float *right, size_t num_frames,
                          float bpm, float drum_peak);

#ifdef __cplusplus
}
#endif
