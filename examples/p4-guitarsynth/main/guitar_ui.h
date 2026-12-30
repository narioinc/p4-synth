#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "p4synth/p4_touch.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_audio_host.h"
#include "guitar_dsp.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Initialize the P4-STRATA 7" touch UI & Layer 1 Settings theme. */
void guitar_ui_init(void);

/** @brief Handle 1:1 native touchscreen events (knobs, 32-engine bank, tabs, settings). */
void guitar_ui_handle_touch(const p4_touch_event_t *ev);

/** @brief Render one 1280x720 RGB565 frame and flush to display. */
void guitar_ui_draw(const p4_usb_audio_host_status_t *ust,
                    const p4_audio_stats_t *ast,
                    const gsynth_telemetry_t *tel);

#ifdef __cplusplus
}
#endif
