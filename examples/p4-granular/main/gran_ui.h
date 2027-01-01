#pragma once

#include "p4synth/p4_touch.h"

#ifdef __cplusplus
extern "C" {
#endif

void gran_ui_register_controls(void);
void gran_ui_handle_touch(const p4_touch_event_t *ev);
void gran_ui_draw(void);

#ifdef __cplusplus
}
#endif
