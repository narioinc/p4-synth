#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "p4synth/p4_ringbuf.h"
#include "p4synth/p4_sdcard.h"
#include "nova_presets.h"
#include "nova_fx_rack.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NOVA_NUM_TRACKS   8
#define NOVA_NUM_STEPS    16
#define NOVA_NUM_DRUMS    8
#define NOVA_SCOPE_LEN    120

typedef enum {
    NOVA_TRK_VA      = 0,
    NOVA_TRK_FM      = 1,
    NOVA_TRK_SAMPLER = 2,
    NOVA_TRK_DRUMS   = 3,
    NOVA_TRK_ACID    = 4,
    NOVA_TRK_PLUCK   = 5,
    NOVA_TRK_CHORD   = 6,
    NOVA_TRK_PERC    = 7,
} nova_track_id_t;

typedef enum {
    NOVA_PAGE_MIX   = 0,
    NOVA_PAGE_SEQ   = 1,
    NOVA_PAGE_SYNTH = 2,
    NOVA_PAGE_FX    = 3,
    NOVA_PAGE_SD    = 4,
    NOVA_PAGE_SET   = 5,
    NOVA_NUM_PAGES  = 6,
} nova_page_t;

/* Control IDs exposed via Layer 1 p4_controls */
enum {
    /* Transport & Global Buttons (with firmware LEDs) */
    NOVA_CTRL_PLAY      = 300,
    NOVA_CTRL_REC       = 301,
    NOVA_CTRL_ARP       = 302,
    NOVA_CTRL_TAPE      = 303, /* Direct-to-SD Stereo WAV Recorder */
    NOVA_CTRL_GEN       = 304, /* Euclidean / Melodic Pattern Generator */
    NOVA_CTRL_MUTE      = 305, /* Mute active track */

    /* Page Buttons (illuminated active page LED) */
    NOVA_CTRL_PG_MIX    = 310,
    NOVA_CTRL_PG_SEQ    = 311,
    NOVA_CTRL_PG_SYNTH  = 312,
    NOVA_CTRL_PG_FX     = 313,
    NOVA_CTRL_PG_SD     = 314,
    NOVA_CTRL_PG_SET    = 315,

    /* Track / SD Studio Encoders & Actions */
    NOVA_CTRL_TRK_ENC   = 320, /* Select active track (0..3) */
    NOVA_CTRL_SMP_ENC   = 321, /* Select Voice / Preset (16 iconic engines per track!) */
    NOVA_CTRL_SLOT_ENC  = 322, /* Select SD project slot (1..8) */
    NOVA_CTRL_SD_SAVE   = 323, /* Save project to SD slot */
    NOVA_CTRL_SD_LOAD   = 324, /* Load project from SD slot */
    NOVA_CTRL_VOICE_PREV= 325, /* Previous voice preset for active track */
    NOVA_CTRL_VOICE_NEXT= 326, /* Next voice preset for active track */

    /* Synth & Filter Knobs (apply to active track) */
    NOVA_CTRL_SHAPE     = 330, /* VA Wave / FM Algo / Sample Start / Drum Pitch */
    NOVA_CTRL_TIMBRE    = 331, /* Detune / FM Index / Loop / Drum Decay */
    NOVA_CTRL_CUTOFF    = 332, /* Filter Cutoff (CC 74) */
    NOVA_CTRL_RESO      = 333, /* Filter Resonance (CC 71) */
    NOVA_CTRL_ATTACK    = 334, /* Amp Attack */
    NOVA_CTRL_DECAY     = 335, /* Amp Decay */
    NOVA_CTRL_SUSTAIN   = 336, /* Amp Sustain */
    NOVA_CTRL_RELEASE   = 337, /* Amp Release */

    /* Mixer, Sequencer & Master FX */
    NOVA_CTRL_TRK_VOL   = 340, /* Active track volume */
    NOVA_CTRL_BPM       = 341, /* Tempo 60..200 BPM */
    NOVA_CTRL_SWING     = 342, /* Sequencer swing 0..50% */
    NOVA_CTRL_DLY_MIX   = 343, /* Stereo ping-pong delay mix */
    NOVA_CTRL_DLY_FB    = 344, /* Delay feedback */
    NOVA_CTRL_REV_MIX   = 345, /* Stereo PSRAM reverb mix */
    NOVA_CTRL_DRIVE     = 346, /* Master bus saturation */
    NOVA_CTRL_GAIN      = 347, /* Layer 1 Master Output Gain boost (1.0x..5.0x) */
    NOVA_CTRL_BRIGHT    = 348, /* 7" DSI Screen Backlight Brightness (5%..100%) */
    NOVA_CTRL_SPK_PA    = 349, /* Onboard NS4150B Speaker PA Enable (0/1) */
    NOVA_CTRL_PANIC     = 350, /* All Notes Off / MIDI Panic */
    NOVA_CTRL_SAVE_CFG  = 351, /* Save Global Settings to NVS Flash */
    NOVA_CTRL_GRAN_MIX  = 352, /* PSRAM Granular Cloud Mix (0..100%) */
    NOVA_CTRL_GRAN_FRZ  = 353, /* Granular Cloud Freeze Toggle */
    NOVA_CTRL_GRAN_PIT  = 354, /* Granular Pitch (-12..+12 semitones) */
    NOVA_CTRL_SC_DUCK   = 355, /* Drums -> Synth Sidechain Ducking (0..100%) */
    NOVA_CTRL_MORPH_X   = 356, /* 4-Scene X/Y Patch Morph X (0..1) */
    NOVA_CTRL_MORPH_Y   = 357, /* 4-Scene X/Y Patch Morph Y (0..1) */
    NOVA_CTRL_LINK_SYNC = 358, /* Wireless Ableton Link Tempo Sync Toggle */
    NOVA_CTRL_VOLUME    = 114, /* Master ES8311 headphone volume (CC 7) */
};

typedef struct {
    uint8_t note;      /* 0 = rest, 1..127 = MIDI note (or bitmask for DRUMS) */
    uint8_t vel;       /* 1..127 */
    uint8_t prob;      /* 0..100% */
    uint8_t gate;      /* 1..4 ticks */
} nova_step_t;

typedef struct {
    float volume;      /* 0..1 */
    float pan;         /* -1..+1 */
    float shape;       /* 0..1 */
    float timbre;      /* 0..1 */
    float cutoff;      /* 0..1 */
    float reso;        /* 0..1 */
    float attack;      /* 0..1 */
    float decay;       /* 0..1 */
    float sustain;     /* 0..1 */
    float release;     /* 0..1 */
    uint8_t muted;
    uint8_t sample_idx;
    uint8_t voice_idx; /* 0..15 iconic synth / kit preset for this track */
    nova_step_t steps[NOVA_NUM_STEPS];
} nova_track_cfg_t;

typedef struct {
    uint32_t magic;
    uint32_t version;
    float    bpm;
    float    swing;
    float    delay_mix;
    float    delay_fb;
    float    reverb_mix;
    float    drive;
    nova_track_cfg_t tracks[NOVA_NUM_TRACKS];
} nova_project_t;

typedef struct {
    nova_page_t page;
    uint8_t     active_track;
    uint8_t     cur_step;
    uint8_t     project_slot;     /* 0..7 -> Slot 1..8 */
    bool        playing;
    bool        recording;
    bool        arp_on;
    float       bpm;
    float       swing;
    float       delay_mix;
    float       delay_fb;
    float       reverb_mix;
    float       drive;
    float       brightness;       /* 0.05 .. 1.0 (5% .. 100%) */
    float       master_vol;       /* 0.0 .. 1.0 (0% .. 100%) */
    float       master_gain;      /* 0.0 .. 1.0 (maps to 1.0x .. 5.0x) */
    bool        speaker_pa;
    float       gran_mix;         /* 0.0 .. 1.0 */
    float       gran_pitch;       /* 0.0 .. 1.0 (maps to -12 .. +12 st) */
    bool        gran_freeze;
    float       sc_duck;          /* 0.0 .. 1.0 */
    float       morph_x;          /* 0.0 .. 1.0 */
    float       morph_y;          /* 0.0 .. 1.0 */
    bool        link_enabled;
    char        prof_hud[64];     /* Live p4_profiler HUD string */
    float       trk_peak[NOVA_NUM_TRACKS];
    int         last_note;
    int         num_sd_samples;
    int         num_sd_drums;
    char        active_sample_name[P4_SD_MAX_NAME];
    char        toast[32];
    int         toast_ticks;
    int8_t      scope[NOVA_SCOPE_LEN];
    nova_track_cfg_t tracks[NOVA_NUM_TRACKS];
    nova_fx_rack_snapshot_t fx_rack;
} nova_ui_snapshot_t;

void nova_engine_init(uint32_t sample_rate);
void nova_engine_load_sd_assets(void);
void nova_engine_handle_ctrl(uint16_t id, float value);
void nova_engine_note_event(bool note_on, uint8_t note, float velocity);
void nova_engine_get_snapshot(nova_ui_snapshot_t *out);
void nova_engine_sync_leds(void);
void nova_engine_toast(const char *msg);
nova_page_t nova_engine_get_page(void);
uint8_t     nova_engine_get_active_track(void);
void        nova_engine_select_track(uint8_t track);
void        nova_engine_toggle_track_mute(uint8_t track);
void        nova_engine_select_voice(uint8_t track, uint8_t voice_idx);
void        nova_engine_step_voice(uint8_t track, int delta);
void        nova_engine_toggle_step(uint8_t track, uint8_t step);
void        nova_engine_select_slot(uint8_t slot);
void        nova_engine_load_settings(void);
void        nova_engine_save_settings(void);

/* Core 1 hard-real-time audio callback */
void nova_engine_render(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx
);

#ifdef __cplusplus
}
#endif
