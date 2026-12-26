#pragma once

#include "nova_engine.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

void nova_ui_register_controls(void);
void nova_ui_register_gestures(void);
void nova_ui_handle_touch(const p4_touch_event_t *ev);
void nova_ui_render(const nova_ui_snapshot_t *snap,
                    const p4_audio_stats_t *ast,
                    const p4_usb_midi_status_t *mst,
                    const p4_sd_status_t *sdt);

#ifdef __cplusplus
}
#endif
