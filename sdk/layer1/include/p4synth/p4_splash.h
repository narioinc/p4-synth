#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_splash.h
 * @brief Procedural Vector-Art Boot Splash Screen Engine for Layer 1 Synths.
 *
 * Renders resolution-independent geometric vector emblems, animated progress bars,
 * and synth branding across both native 1280x720 HD DSI touchscreens and 240x240
 * WebUI virtual displays immediately after p4_display_init().
 */

typedef enum {
    P4_SPLASH_NOVA = 0,     /*!< Cosmic 4-orbit star + stereo wave (P4-NOVA) */
    P4_SPLASH_CHOP,         /*!< Sliced waveform + diagonal blade + 4x4 pad emblem (P4-CHOP) */
    P4_SPLASH_GRANULAR,     /*!< Hann-window arc + orbiting grain cloud constellation (P4-Granular) */
    P4_SPLASH_FM8,          /*!< 8-operator DX/FM carrier-modulator graph (P4-FM8) */
    P4_SPLASH_STUDIO,       /*!< Harmonic FFT spectrum prism + wavetable wave (P4-STUDIO) */
    P4_SPLASH_GROOVEBOX,    /*!< 16-step Euclidean rhythm polygon ring (P4-Groovebox) */
    P4_SPLASH_CUSTOM,       /*!< User-supplied custom vector art callback */
} p4_splash_theme_t;

typedef void (*p4_splash_custom_cb_t)(int cx, int cy, int radius, float progress, void *ctx);

typedef struct {
    const char           *title;        /*!< Main synth title (e.g. "P4-NOVA") */
    const char           *subtitle;     /*!< Short tagline (e.g. "4-TRACK GROOVEBOX") */
    const char           *version;      /*!< Optional version badge (e.g. "LAYER 1 SDK") */
    p4_splash_theme_t     theme;        /*!< Built-in vector-art theme or P4_SPLASH_CUSTOM */
    uint16_t              accent_col;   /*!< Primary RGB565 accent (0 = theme default) */
    uint16_t              accent2_col;  /*!< Secondary RGB565 accent (0 = theme default) */
    uint32_t              duration_ms;  /*!< Total splash duration in ms (0 = default 1000 ms) */
    p4_splash_custom_cb_t custom_cb;    /*!< Optional custom vector draw callback */
    void                 *custom_ctx;   /*!< User context passed to custom_cb */
} p4_splash_config_t;

/**
 * @brief Render and animate a vector-art boot splash screen on the active display.
 *
 * Automatically adapts layout, line thickness, and typography to either 1280x720 HD
 * or 240x240 compact displays. Safe to call right after p4_display_init() /
 * p4_display_init_native().
 */
void p4_splash_show(const p4_splash_config_t *cfg);

#ifdef __cplusplus
}
#endif
