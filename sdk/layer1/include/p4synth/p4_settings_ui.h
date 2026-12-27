#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "p4synth/p4_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_settings_ui.h
 * @brief Themeable Layer 1 Global System Settings Overlay (1280x720 7" Touch LCD).
 *
 * Provides every synth with the exact global settings suite from P4-NOVA —
 * Screen Brightness, Master Volume, Output Gain Boost, Speaker PA toggle,
 * NVS Save Config, MIDI Panic, Software Reboot, Multi-Slot Flash OTA Switcher,
 * microSD Firmware Launcher (/sdcard/firmwares/), and live Core 1 CPU/SD telemetry —
 * rendered natively in each synth's own hardware color theme.
 */

typedef struct {
    const char *synth_title;     /*!< Header badge title (e.g. "P4-MARS8", "PATCH-26") */
    uint16_t    bg;              /*!< Full-screen chassis / background color */
    uint16_t    panel;           /*!< Card / inset sub-panel color */
    uint16_t    panel2;          /*!< Slider track / inactive button color */
    uint16_t    border;          /*!< Panel & button outline color */
    uint16_t    accent;          /*!< Primary accent (header, active tabs, sliders) */
    uint16_t    accent2;         /*!< Secondary accent (SD tab, active badges) */
    uint16_t    text;            /*!< Primary text color on bg/panel */
    uint16_t    text_on_accent;  /*!< Contrasting text on accent-filled buttons */
    uint16_t    muted;           /*!< Dimmed / secondary caption color */
    uint16_t    danger;          /*!< Reboot / destructive button fill */
    void (*on_panic)(void);      /*!< Optional synth-specific all-notes-off callback */
} p4_settings_theme_t;

/** @brief Load persisted global settings (brightness/vol/gain/PA) from NVS and apply. */
void p4_settings_init(void);

/** @brief Open the full-screen themed Global Settings overlay (refreshes OTA & SD lists). */
void p4_settings_open(void);

/** @brief Close the Global Settings overlay and return to the synth panel. */
void p4_settings_close(void);

/** @brief Returns true while the Global Settings overlay is visible. */
bool p4_settings_is_open(void);

/** @brief Draw a compact themed Settings gear icon + "SET" button at (x, y, w, h). */
void p4_settings_draw_button(int x, int y, int w, int h, const p4_settings_theme_t *th);

/** @brief Render the full 1280x720 themed Global Settings screen into the Layer 1 framebuffer. */
void p4_settings_draw(const p4_settings_theme_t *th);

/**
 * @brief Route touch events to the Global Settings overlay when open.
 * @return true if the overlay is open and consumed the event (caller should redraw & return).
 */
bool p4_settings_handle_touch(const p4_touch_event_t *ev, const p4_settings_theme_t *th);

#ifdef __cplusplus
}
#endif
