#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"
#include "p4synth/p4_ringbuf.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_midi_surface.h
 * @brief Universal USB-MIDI Controller Surface, VID:PID Profiles & Persistent MIDI Learn.
 *
 * Auto-matches connected MIDI keyboards (Akai MPK Mini Mk4, Arturia MiniLab 3,
 * Novation Launchkey Mk3/Mk4, KORG nanoKONTROL2) into unified knob/pad/transport
 * events with microSD MIDI Learn maps and RGB pad / OLED feedback.
 */

#define P4_SURFACE_MAX_PROFILES 16
#define P4_SURFACE_MAX_LEARN    48

typedef enum {
    P4_SURF_EVT_KNOB = 0,     /*!< Knob/encoder move (index 0..15, value 0..1 or relative delta) */
    P4_SURF_EVT_PAD_DOWN,     /*!< Drum/trigger pad hit (index 0..15, velocity 0..1) */
    P4_SURF_EVT_PAD_UP,       /*!< Drum/trigger pad release */
    P4_SURF_EVT_TRANSPORT,    /*!< index: 0=PLAY, 1=STOP, 2=REC, 3=QUANTIZE, 4=LOOP */
    P4_SURF_EVT_BANK,         /*!< Bank switch (index 0=A, 1=B) */
} p4_surface_evt_type_t;

typedef struct {
    p4_surface_evt_type_t type;
    uint8_t  index;
    float    value;           /*!< Normalized 0..1 (or signed delta if is_relative == true) */
    bool     is_relative;
} p4_surface_event_t;

typedef void (*p4_surface_cb_t)(const p4_surface_event_t *ev, void *user_ctx);

/**
 * @brief Pluggable hardware controller profile descriptor (matched by USB VID:PID).
 *        Allows vendor-specific knobs, pads, relative encoders, RGB LEDs, and OLEDs
 *        without coupling synth firmware to a single MIDI keyboard.
 */
typedef struct {
    const char *name;
    uint16_t    vid;          /*!< USB Vendor ID (0x0000 = wildcard fallback) */
    uint16_t    pid;          /*!< USB Product ID (0x0000 = wildcard fallback) */
    bool        (*translate)(const p4_event_t *in_ev, p4_surface_event_t *out_ev);
    esp_err_t   (*set_pad_rgb)(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b);
    esp_err_t   (*set_oled_text)(const char *line1, const char *line2);
} p4_midi_profile_t;

/* ---- Built-In Hardware Controller Profiles (auto-registered in p4_surface_init) ---- */
extern const p4_midi_profile_t p4_profile_akai_mpk_mini_mk4;
extern const p4_midi_profile_t p4_profile_arturia_minilab3;
extern const p4_midi_profile_t p4_profile_novation_launchkey_mini_mk3;
extern const p4_midi_profile_t p4_profile_novation_launchkey_mini_mk4;
extern const p4_midi_profile_t p4_profile_novation_launchkey_mk3;
extern const p4_midi_profile_t p4_profile_korg_nanokontrol2;
extern const p4_midi_profile_t p4_profile_mvave_smc_pad;

/**
 * @brief Initialize the Universal MIDI Control Surface + register all built-in profiles
 *        (Akai MPK Mini Mk4, Arturia MiniLab 3, Novation Launchkey Mk3/Mk4,
 *        KORG nanoKONTROL2, and Generic Class-Compliant MIDI).
 */
esp_err_t p4_surface_init(p4_surface_cb_t cb, void *user_ctx);

/**
 * @brief Register an additional custom VID:PID controller profile (e.g. Arturia, Novation).
 */
esp_err_t p4_surface_register_profile(const p4_midi_profile_t *profile);

/**
 * @brief Feed an incoming USB/UART MIDI event into the active controller profile & MIDI Learn.
 * @return true if consumed by MIDI Learn or the active controller profile.
 */
bool p4_surface_process_midi(const p4_event_t *ev);

/**
 * @brief Return the name of the currently matched controller profile.
 */
const char *p4_surface_active_profile_name(void);

/* ---- Universal MIDI Learn + microSD Persistence (/sdcard/midi_maps/<VID>_<PID>.json) ---- */
void      p4_surface_learn_start(uint16_t target_ctrl_id);
void      p4_surface_learn_cancel(void);
bool      p4_surface_is_learning(uint16_t *out_target_ctrl_id);
esp_err_t p4_surface_save_map(void);
esp_err_t p4_surface_load_map(void);
void      p4_surface_clear_map(void);

/* ---- Controller Hardware Feedback (dispatched to active profile's USB-MIDI OUT / SysEx) ---- */
esp_err_t p4_surface_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b);
esp_err_t p4_surface_set_oled_text(const char *line1, const char *line2);

#ifdef __cplusplus
}
#endif
