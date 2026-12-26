#include "p4synth/p4_touch.h"
#include "p4synth/p4_display.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_timer.h"
#include "esp_log.h"

static const char *TAG = "p4_touch";

#define P4_TOUCH_QUEUE_LEN          32
#define P4_TOUCH_GESTURE_QUEUE_LEN  16
#define P4_RAD_TO_DEG               57.2957795f

typedef struct {
    bool     active;
    bool     cancelled;  /* True when single-touch contact was claimed by an X-finger gesture */
    int16_t  x;
    int16_t  y;
    int16_t  start_x;
    int16_t  start_y;
    float    fx;         /* 1-Euro filtered X */
    float    fy;         /* 1-Euro filtered Y */
    float    dx_hat;     /* 1-Euro filtered dX/dt */
    float    dy_hat;     /* 1-Euro filtered dY/dt */
    float    pressure;
    uint32_t last_ms;
    uint32_t down_ms;
    bool     long_fired;
    bool     moved_past_slop;
    p4_touch_source_type_t source;
} touch_slot_t;

typedef struct {
    p4_touch_cb_t cb;
    void         *ctx;
} touch_listener_t;

typedef struct {
    p4_touch_gesture_cb_t cb;
    void                 *ctx;
} touch_gesture_listener_t;

typedef struct {
    p4_touch_source_desc_t desc;
    uint32_t               last_poll_ms;
} touch_source_entry_t;

typedef struct {
    uint8_t  prev_active;
    uint8_t  peak_fingers;
    uint32_t chord_start_ms;
    int16_t  start_cx;
    int16_t  start_cy;
    int16_t  last_cx;
    int16_t  last_cy;
    float    start_radius;
    float    last_scale;
    float    start_angle_deg;
    float    last_angle_deg;
    bool     moved_past_slop;
    bool     swipe_fired;
    bool     long_fired;
    bool     pinch_active;
    bool     rotate_active;
} gesture_state_t;

static p4_touch_config_t         s_cfg = P4_TOUCH_CONFIG_DEFAULT();
static p4_touch_gesture_config_t s_gcfg = P4_TOUCH_GESTURE_CONFIG_DEFAULT();
static p4_touch_calibration_t    s_calib = P4_TOUCH_CALIB_DEFAULT(240, 240);
static touch_slot_t              s_slots[P4_TOUCH_MAX_POINTS];
static gesture_state_t           s_gstate;

static touch_source_entry_t      s_sources[P4_TOUCH_MAX_SOURCES];
static size_t                    s_num_sources = 0;

static touch_listener_t          s_listeners[P4_TOUCH_MAX_LISTENERS];
static size_t                    s_num_listeners = 0;

static touch_gesture_listener_t  s_gest_listeners[P4_TOUCH_MAX_GESTURE_LISTENERS];
static size_t                    s_num_gest_listeners = 0;

static p4_touch_gesture_binding_t s_gest_bindings[P4_TOUCH_MAX_GESTURE_BINDINGS];
static size_t                     s_num_gest_bindings = 0;

static p4_touch_event_t          s_ev_q[P4_TOUCH_QUEUE_LEN];
static volatile uint32_t         s_q_head = 0;
static volatile uint32_t         s_q_tail = 0;

static p4_touch_gesture_t        s_gest_q[P4_TOUCH_GESTURE_QUEUE_LEN];
static volatile uint32_t         s_gq_head = 0;
static volatile uint32_t         s_gq_tail = 0;

static SemaphoreHandle_t         s_lock = NULL;
static bool                      s_inited = false;
static bool                      s_poller_started = false;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
}

static uint8_t count_active_locked(void)
{
    uint8_t c = 0;
    for (size_t i = 0; i < P4_TOUCH_MAX_POINTS; i++) {
        if (s_slots[i].active) c++;
    }
    return c;
}

static float wrap_angle_deg(float deg)
{
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

static void emit_event(const p4_touch_event_t *ev)
{
    /* Push into ring queue for polling consumers */
    uint32_t next = (s_q_head + 1u) % P4_TOUCH_QUEUE_LEN;
    if (next != s_q_tail) {
        s_ev_q[s_q_head] = *ev;
        s_q_head = next;
    }

    /* Snapshot listeners so callbacks can safely call touch APIs */
    touch_listener_t snap[P4_TOUCH_MAX_LISTENERS];
    size_t n = s_num_listeners;
    if (n > P4_TOUCH_MAX_LISTENERS) n = P4_TOUCH_MAX_LISTENERS;
    memcpy(snap, s_listeners, n * sizeof(touch_listener_t));

    for (size_t i = 0; i < n; i++) {
        if (snap[i].cb) {
            snap[i].cb(ev, snap[i].ctx);
        }
    }
}

static void emit_gesture(const p4_touch_gesture_t *g)
{
    /* Push into gesture ring queue */
    uint32_t next = (s_gq_head + 1u) % P4_TOUCH_GESTURE_QUEUE_LEN;
    if (next != s_gq_tail) {
        s_gest_q[s_gq_head] = *g;
        s_gq_head = next;
    }

    /* Snapshot gesture listeners */
    touch_gesture_listener_t lsnap[P4_TOUCH_MAX_GESTURE_LISTENERS];
    size_t ln = s_num_gest_listeners;
    if (ln > P4_TOUCH_MAX_GESTURE_LISTENERS) ln = P4_TOUCH_MAX_GESTURE_LISTENERS;
    memcpy(lsnap, s_gest_listeners, ln * sizeof(touch_gesture_listener_t));
    for (size_t i = 0; i < ln; i++) {
        if (lsnap[i].cb) {
            lsnap[i].cb(g, lsnap[i].ctx);
        }
    }

    /* Snapshot declarative X-finger bindings */
    p4_touch_gesture_binding_t bsnap[P4_TOUCH_MAX_GESTURE_BINDINGS];
    size_t bn = s_num_gest_bindings;
    if (bn > P4_TOUCH_MAX_GESTURE_BINDINGS) bn = P4_TOUCH_MAX_GESTURE_BINDINGS;
    memcpy(bsnap, s_gest_bindings, bn * sizeof(p4_touch_gesture_binding_t));
    for (size_t i = 0; i < bn; i++) {
        const p4_touch_gesture_binding_t *b = &bsnap[i];
        if (!b->action || b->type != g->type) continue;
        if (b->fingers != 0 && b->fingers != g->fingers) continue;
        if (b->type == P4_GESTURE_MULTI_SWIPE &&
            b->swipe_dir != P4_SWIPE_NONE &&
            b->swipe_dir != g->swipe_dir) {
            continue;
        }
        b->action(g, b->user_ctx);
    }
}

static void map_raw_to_screen(const p4_touch_calibration_t *c,
                              uint16_t raw_x, uint16_t raw_y,
                              int16_t *out_x, int16_t *out_y)
{
    int32_t rx = (int32_t)raw_x;
    int32_t ry = (int32_t)raw_y;
    if (c->swap_xy) {
        int32_t tmp = rx; rx = ry; ry = tmp;
    }
    int32_t xspan = (int32_t)c->raw_x_max - (int32_t)c->raw_x_min;
    int32_t yspan = (int32_t)c->raw_y_max - (int32_t)c->raw_y_min;
    if (xspan == 0) xspan = 1;
    if (yspan == 0) yspan = 1;

    int32_t sx = ((rx - (int32_t)c->raw_x_min) * (int32_t)c->screen_w) / xspan;
    int32_t sy = ((ry - (int32_t)c->raw_y_min) * (int32_t)c->screen_h) / yspan;

    if (c->invert_x) sx = (int32_t)c->screen_w - 1 - sx;
    if (c->invert_y) sy = (int32_t)c->screen_h - 1 - sy;

    if (sx < 0) sx = 0;
    if (sx >= (int32_t)c->screen_w) sx = (int32_t)c->screen_w - 1;
    if (sy < 0) sy = 0;
    if (sy >= (int32_t)c->screen_h) sy = (int32_t)c->screen_h - 1;

    *out_x = (int16_t)sx;
    *out_y = (int16_t)sy;
}

static void cancel_active_pointers_locked(uint32_t t_ms,
                                          p4_touch_event_t *out_evs,
                                          size_t *out_count,
                                          size_t max_evs)
{
    if (!s_gcfg.cancel_single_on_gesture) return;
    if (s_num_gest_listeners == 0 && s_num_gest_bindings == 0) return;
    uint8_t act = count_active_locked();
    for (uint8_t id = 0; id < P4_TOUCH_MAX_POINTS; id++) {
        touch_slot_t *sl = &s_slots[id];
        if (sl->active && !sl->cancelled) {
            sl->cancelled = true;
            if (*out_count < max_evs) {
                out_evs[(*out_count)++] = (p4_touch_event_t){
                    .type = P4_TOUCH_CANCEL,
                    .source = sl->source,
                    .pointer_id = id,
                    .active_count = act,
                    .x = sl->x, .y = sl->y,
                    .dx = 0, .dy = 0,
                    .start_x = sl->start_x, .start_y = sl->start_y,
                    .pressure = 0.0f,
                    .timestamp_ms = t_ms,
                };
            }
        }
    }
}

static void process_point_locked(p4_touch_source_type_t src,
                                 uint8_t id,
                                 int16_t x, int16_t y,
                                 float pressure,
                                 bool pressed,
                                 uint32_t t_ms,
                                 p4_touch_event_t *out_evs,
                                 size_t *out_count,
                                 size_t max_evs)
{
    if (id >= P4_TOUCH_MAX_POINTS) return;
    if (x < 0) x = 0;
    if (x >= (int16_t)s_cfg.screen_w) x = (int16_t)s_cfg.screen_w - 1;
    if (y < 0) y = 0;
    if (y >= (int16_t)s_cfg.screen_h) y = (int16_t)s_cfg.screen_h - 1;
    if (pressure < 0.0f) pressure = 0.0f;
    if (pressure > 1.0f) pressure = 1.0f;

    touch_slot_t *sl = &s_slots[id];

    if (pressed && !sl->active) {
        sl->active = true;
        sl->cancelled = false;
        sl->x = sl->start_x = x;
        sl->y = sl->start_y = y;
        sl->fx = (float)x;
        sl->fy = (float)y;
        sl->dx_hat = 0.0f;
        sl->dy_hat = 0.0f;
        sl->pressure = pressure > 0.0f ? pressure : 1.0f;
        sl->last_ms = t_ms;
        sl->down_ms = t_ms;
        sl->long_fired = false;
        sl->moved_past_slop = false;
        sl->source = src;

        if (*out_count < max_evs) {
            out_evs[(*out_count)++] = (p4_touch_event_t){
                .type = P4_TOUCH_DOWN,
                .source = src,
                .pointer_id = id,
                .active_count = count_active_locked(),
                .x = x, .y = y,
                .dx = 0, .dy = 0,
                .start_x = x, .start_y = y,
                .pressure = sl->pressure,
                .timestamp_ms = t_ms,
            };
        }
    } else if (pressed && sl->active) {
        /* 1-Euro adaptive low-pass filter: rock-solid when finger holds still, zero lag on fast sweeps */
        float dt = (float)(t_ms - sl->last_ms) * 0.001f;
        if (dt < 0.004f) dt = 0.008f;
        if (dt > 0.100f) dt = 0.100f;
        sl->last_ms = t_ms;
        sl->pressure = pressure > 0.0f ? pressure : 1.0f;

        const float d_cutoff = 1.0f;
        const float min_cutoff = 1.8f;
        const float beta = 0.045f;
        const float two_pi = 6.2831853f;
        float alpha_d = 1.0f / (1.0f + (1.0f / (two_pi * d_cutoff * dt)));

        float edx = ((float)x - sl->fx) / dt;
        float edy = ((float)y - sl->fy) / dt;
        sl->dx_hat += alpha_d * (edx - sl->dx_hat);
        sl->dy_hat += alpha_d * (edy - sl->dy_hat);

        float cx = min_cutoff + beta * fabsf(sl->dx_hat);
        float cy = min_cutoff + beta * fabsf(sl->dy_hat);
        float ax = 1.0f / (1.0f + (1.0f / (two_pi * cx * dt)));
        float ay = 1.0f / (1.0f + (1.0f / (two_pi * cy * dt)));
        sl->fx += ax * ((float)x - sl->fx);
        sl->fy += ay * ((float)y - sl->fy);

        int16_t filt_x = (int16_t)(sl->fx + 0.5f);
        int16_t filt_y = (int16_t)(sl->fy + 0.5f);
        if (filt_x < 0) filt_x = 0;
        if (filt_x >= (int16_t)s_cfg.screen_w) filt_x = (int16_t)s_cfg.screen_w - 1;
        if (filt_y < 0) filt_y = 0;
        if (filt_y >= (int16_t)s_cfg.screen_h) filt_y = (int16_t)s_cfg.screen_h - 1;

        int16_t dx = filt_x - sl->x;
        int16_t dy = filt_y - sl->y;
        int16_t sx_diff = filt_x - sl->start_x;
        int16_t sy_diff = filt_y - sl->start_y;
        if (abs(sx_diff) > s_cfg.tap_slop_px || abs(sy_diff) > s_cfg.tap_slop_px) {
            sl->moved_past_slop = true;
        }
        if (abs(dx) >= s_cfg.move_threshold_px || abs(dy) >= s_cfg.move_threshold_px) {
            sl->x = filt_x;
            sl->y = filt_y;
            if (!sl->cancelled && *out_count < max_evs) {
                out_evs[(*out_count)++] = (p4_touch_event_t){
                    .type = P4_TOUCH_MOVE,
                    .source = src,
                    .pointer_id = id,
                    .active_count = count_active_locked(),
                    .x = filt_x, .y = filt_y,
                    .dx = dx, .dy = dy,
                    .start_x = sl->start_x, .start_y = sl->start_y,
                    .pressure = sl->pressure,
                    .timestamp_ms = t_ms,
                };
            }
        }
        if (!sl->cancelled && !sl->long_fired && !sl->moved_past_slop &&
            (t_ms - sl->down_ms) >= s_cfg.long_press_ms) {
            sl->long_fired = true;
            if (*out_count < max_evs) {
                out_evs[(*out_count)++] = (p4_touch_event_t){
                    .type = P4_TOUCH_LONG_PRESS,
                    .source = src,
                    .pointer_id = id,
                    .active_count = count_active_locked(),
                    .x = sl->x, .y = sl->y,
                    .dx = 0, .dy = 0,
                    .start_x = sl->start_x, .start_y = sl->start_y,
                    .pressure = sl->pressure,
                    .timestamp_ms = t_ms,
                };
            }
        }
    } else if (!pressed && sl->active) {
        bool was_cancelled = sl->cancelled;
        bool is_tap = !was_cancelled && !sl->moved_past_slop && !sl->long_fired &&
                      (t_ms - sl->down_ms) <= s_cfg.tap_max_ms;
        int16_t ux = x;
        int16_t uy = y;
        int16_t start_x = sl->start_x;
        int16_t start_y = sl->start_y;
        sl->active = false;
        sl->cancelled = false;
        uint8_t act_after = count_active_locked();

        if (!was_cancelled && *out_count < max_evs) {
            out_evs[(*out_count)++] = (p4_touch_event_t){
                .type = P4_TOUCH_UP,
                .source = src,
                .pointer_id = id,
                .active_count = act_after,
                .x = ux, .y = uy,
                .dx = ux - sl->x, .dy = uy - sl->y,
                .start_x = start_x, .start_y = start_y,
                .pressure = 0.0f,
                .timestamp_ms = t_ms,
            };
        }
        if (is_tap && *out_count < max_evs) {
            out_evs[(*out_count)++] = (p4_touch_event_t){
                .type = P4_TOUCH_TAP,
                .source = src,
                .pointer_id = id,
                .active_count = act_after,
                .x = ux, .y = uy,
                .dx = 0, .dy = 0,
                .start_x = start_x, .start_y = start_y,
                .pressure = 0.0f,
                .timestamp_ms = t_ms,
            };
        }
    }
}

static void compute_chord_geometry_locked(uint8_t *out_cnt,
                                          int16_t *out_cx, int16_t *out_cy,
                                          float *out_radius, float *out_angle_deg)
{
    int32_t sx = 0, sy = 0;
    uint8_t cnt = 0;
    int16_t pts_x[P4_TOUCH_MAX_POINTS];
    int16_t pts_y[P4_TOUCH_MAX_POINTS];

    for (size_t i = 0; i < P4_TOUCH_MAX_POINTS; i++) {
        if (s_slots[i].active) {
            pts_x[cnt] = s_slots[i].x;
            pts_y[cnt] = s_slots[i].y;
            sx += pts_x[cnt];
            sy += pts_y[cnt];
            cnt++;
        }
    }

    *out_cnt = cnt;
    if (cnt == 0) {
        *out_cx = s_gstate.last_cx;
        *out_cy = s_gstate.last_cy;
        *out_radius = 0.0f;
        *out_angle_deg = 0.0f;
        return;
    }

    float fcx = (float)sx / (float)cnt;
    float fcy = (float)sy / (float)cnt;
    *out_cx = (int16_t)(fcx + 0.5f);
    *out_cy = (int16_t)(fcy + 0.5f);

    float rad_sum = 0.0f;
    for (uint8_t i = 0; i < cnt; i++) {
        float dx = (float)pts_x[i] - fcx;
        float dy = (float)pts_y[i] - fcy;
        rad_sum += sqrtf(dx * dx + dy * dy);
    }
    *out_radius = rad_sum / (float)cnt;

    if (cnt == 2) {
        *out_angle_deg = atan2f((float)(pts_y[1] - pts_y[0]),
                                (float)(pts_x[1] - pts_x[0])) * P4_RAD_TO_DEG;
    } else {
        *out_angle_deg = s_gstate.last_angle_deg;
    }
}

static void push_gesture(p4_touch_gesture_t *out_g, size_t *g_cnt, size_t max_g,
                         const p4_touch_gesture_t *g)
{
    if (*g_cnt < max_g) {
        out_g[(*g_cnt)++] = *g;
    }
}

static void update_gestures_locked(uint32_t t_ms,
                                   p4_touch_event_t *out_evs, size_t *ev_cnt, size_t max_evs,
                                   p4_touch_gesture_t *out_g, size_t *g_cnt, size_t max_g)
{
    uint8_t cnt = 0;
    int16_t cx = 0, cy = 0;
    float radius = 0.0f;
    float angle_deg = 0.0f;
    compute_chord_geometry_locked(&cnt, &cx, &cy, &radius, &angle_deg);

    if (cnt > 0) {
        s_gstate.last_cx = cx;
        s_gstate.last_cy = cy;
    }

    /* Emit CHORD_CHANGE whenever active finger count changes */
    if (cnt != s_gstate.prev_active) {
        p4_touch_gesture_t cg = {
            .type = P4_GESTURE_CHORD_CHANGE,
            .phase = P4_GESTURE_PHASE_DISCRETE,
            .fingers = cnt,
            .prev_fingers = s_gstate.prev_active,
            .cx = cx, .cy = cy,
            .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
            .duration_ms = (s_gstate.peak_fingers >= 2) ? (t_ms - s_gstate.chord_start_ms) : 0,
            .timestamp_ms = t_ms,
        };
        push_gesture(out_g, g_cnt, max_g, &cg);
    }

    /* End continuous gestures if finger count drops below 2 */
    if (cnt < 2) {
        if (s_gstate.pinch_active) {
            p4_touch_gesture_t pg = {
                .type = P4_GESTURE_PINCH,
                .phase = P4_GESTURE_PHASE_END,
                .fingers = s_gstate.peak_fingers,
                .cx = cx, .cy = cy,
                .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                .scale = s_gstate.last_scale,
                .delta_scale = 1.0f,
                .duration_ms = t_ms - s_gstate.chord_start_ms,
                .timestamp_ms = t_ms,
            };
            push_gesture(out_g, g_cnt, max_g, &pg);
            s_gstate.pinch_active = false;
        }
        if (s_gstate.rotate_active) {
            p4_touch_gesture_t rg = {
                .type = P4_GESTURE_ROTATE,
                .phase = P4_GESTURE_PHASE_END,
                .fingers = 2,
                .cx = cx, .cy = cy,
                .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                .angle_deg = wrap_angle_deg(s_gstate.last_angle_deg - s_gstate.start_angle_deg),
                .delta_deg = 0.0f,
                .duration_ms = t_ms - s_gstate.chord_start_ms,
                .timestamp_ms = t_ms,
            };
            push_gesture(out_g, g_cnt, max_g, &rg);
            s_gstate.rotate_active = false;
        }
    }

    /* All fingers lifted -> finalize MULTI_TAP if eligible, then reset chord state */
    if (cnt == 0) {
        if (s_gstate.peak_fingers >= 2 &&
            !s_gstate.swipe_fired &&
            !s_gstate.long_fired &&
            !s_gstate.pinch_active &&
            !s_gstate.rotate_active &&
            !s_gstate.moved_past_slop &&
            (t_ms - s_gstate.chord_start_ms) <= s_gcfg.multi_tap_max_ms) {
            p4_touch_gesture_t tg = {
                .type = P4_GESTURE_MULTI_TAP,
                .phase = P4_GESTURE_PHASE_DISCRETE,
                .fingers = s_gstate.peak_fingers,
                .cx = s_gstate.start_cx, .cy = s_gstate.start_cy,
                .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                .duration_ms = t_ms - s_gstate.chord_start_ms,
                .timestamp_ms = t_ms,
            };
            push_gesture(out_g, g_cnt, max_g, &tg);
        }
        memset(&s_gstate, 0, sizeof(s_gstate));
        s_gstate.last_cx = cx;
        s_gstate.last_cy = cy;
        return;
    }

    /* Chord formation / promotion within chord_window_ms */
    if (cnt >= 2) {
        bool locked = s_gstate.swipe_fired || s_gstate.long_fired ||
                      s_gstate.pinch_active || s_gstate.rotate_active;
        if (s_gstate.peak_fingers < 2) {
            s_gstate.peak_fingers = cnt;
            s_gstate.chord_start_ms = t_ms;
            s_gstate.start_cx = cx;
            s_gstate.start_cy = cy;
            s_gstate.start_radius = radius;
            s_gstate.last_scale = 1.0f;
            s_gstate.start_angle_deg = angle_deg;
            s_gstate.last_angle_deg = angle_deg;
            s_gstate.moved_past_slop = false;
            s_gstate.swipe_fired = false;
            s_gstate.long_fired = false;
            cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);
        } else if (!locked && cnt > s_gstate.peak_fingers &&
                   (t_ms - s_gstate.chord_start_ms) <= s_gcfg.chord_window_ms) {
            s_gstate.peak_fingers = cnt;
            s_gstate.start_cx = cx;
            s_gstate.start_cy = cy;
            s_gstate.start_radius = radius;
            s_gstate.last_scale = 1.0f;
            s_gstate.start_angle_deg = angle_deg;
            s_gstate.last_angle_deg = angle_deg;
            cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);
        }

        int16_t dx = cx - s_gstate.start_cx;
        int16_t dy = cy - s_gstate.start_cy;
        if (abs(dx) > s_gcfg.multi_tap_slop_px || abs(dy) > s_gcfg.multi_tap_slop_px) {
            s_gstate.moved_past_slop = true;
        }

        /* 1) Continuous PINCH (2+ fingers) */
        if (!s_gstate.swipe_fired && !s_gstate.long_fired && s_gstate.start_radius > 8.0f) {
            float rad_diff = fabsf(radius - s_gstate.start_radius);
            if (!s_gstate.pinch_active && rad_diff >= (float)s_gcfg.pinch_min_px) {
                s_gstate.pinch_active = true;
                s_gstate.moved_past_slop = true;
                cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);
                float sc = radius / s_gstate.start_radius;
                s_gstate.last_scale = sc;
                p4_touch_gesture_t pg = {
                    .type = P4_GESTURE_PINCH,
                    .phase = P4_GESTURE_PHASE_BEGIN,
                    .fingers = cnt,
                    .cx = cx, .cy = cy,
                    .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                    .dx = dx, .dy = dy,
                    .scale = sc,
                    .delta_scale = sc,
                    .duration_ms = t_ms - s_gstate.chord_start_ms,
                    .timestamp_ms = t_ms,
                };
                push_gesture(out_g, g_cnt, max_g, &pg);
            } else if (s_gstate.pinch_active) {
                float sc = radius / s_gstate.start_radius;
                float dsc = (s_gstate.last_scale > 0.001f) ? (sc / s_gstate.last_scale) : 1.0f;
                if (fabsf(sc - s_gstate.last_scale) >= 0.01f) {
                    s_gstate.last_scale = sc;
                    p4_touch_gesture_t pg = {
                        .type = P4_GESTURE_PINCH,
                        .phase = P4_GESTURE_PHASE_UPDATE,
                        .fingers = cnt,
                        .cx = cx, .cy = cy,
                        .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                        .dx = dx, .dy = dy,
                        .scale = sc,
                        .delta_scale = dsc,
                        .duration_ms = t_ms - s_gstate.chord_start_ms,
                        .timestamp_ms = t_ms,
                    };
                    push_gesture(out_g, g_cnt, max_g, &pg);
                }
            }
        }

        /* 2) Continuous ROTATE (2 fingers) */
        if (cnt == 2 && !s_gstate.swipe_fired && !s_gstate.long_fired) {
            float total_deg = wrap_angle_deg(angle_deg - s_gstate.start_angle_deg);
            if (!s_gstate.rotate_active && fabsf(total_deg) >= s_gcfg.rotate_min_deg) {
                s_gstate.rotate_active = true;
                s_gstate.moved_past_slop = true;
                cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);
                s_gstate.last_angle_deg = angle_deg;
                p4_touch_gesture_t rg = {
                    .type = P4_GESTURE_ROTATE,
                    .phase = P4_GESTURE_PHASE_BEGIN,
                    .fingers = 2,
                    .cx = cx, .cy = cy,
                    .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                    .dx = dx, .dy = dy,
                    .angle_deg = total_deg,
                    .delta_deg = total_deg,
                    .duration_ms = t_ms - s_gstate.chord_start_ms,
                    .timestamp_ms = t_ms,
                };
                push_gesture(out_g, g_cnt, max_g, &rg);
            } else if (s_gstate.rotate_active) {
                float d_deg = wrap_angle_deg(angle_deg - s_gstate.last_angle_deg);
                if (fabsf(d_deg) >= 1.0f) {
                    s_gstate.last_angle_deg = angle_deg;
                    p4_touch_gesture_t rg = {
                        .type = P4_GESTURE_ROTATE,
                        .phase = P4_GESTURE_PHASE_UPDATE,
                        .fingers = 2,
                        .cx = cx, .cy = cy,
                        .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                        .dx = dx, .dy = dy,
                        .angle_deg = total_deg,
                        .delta_deg = d_deg,
                        .duration_ms = t_ms - s_gstate.chord_start_ms,
                        .timestamp_ms = t_ms,
                    };
                    push_gesture(out_g, g_cnt, max_g, &rg);
                }
            }
        }

        /* 3) Discrete X-finger MULTI_SWIPE */
        if (!s_gstate.pinch_active && !s_gstate.rotate_active &&
            !s_gstate.swipe_fired && !s_gstate.long_fired) {
            float dist = sqrtf((float)dx * (float)dx + (float)dy * (float)dy);
            float rad_diff = fabsf(radius - s_gstate.start_radius);
            if (dist >= (float)s_gcfg.swipe_min_px &&
                rad_diff < (float)s_gcfg.swipe_min_px * 0.75f) {
                s_gstate.swipe_fired = true;
                s_gstate.moved_past_slop = true;
                cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);

                p4_touch_swipe_dir_t dir = P4_SWIPE_NONE;
                if (abs(dx) >= abs(dy)) {
                    dir = (dx > 0) ? P4_SWIPE_RIGHT : P4_SWIPE_LEFT;
                } else {
                    dir = (dy > 0) ? P4_SWIPE_DOWN : P4_SWIPE_UP;
                }
                uint32_t dur = t_ms - s_gstate.chord_start_ms;
                float vel = (dur > 0) ? (dist * 1000.0f / (float)dur) : 0.0f;

                p4_touch_gesture_t sg = {
                    .type = P4_GESTURE_MULTI_SWIPE,
                    .phase = P4_GESTURE_PHASE_DISCRETE,
                    .fingers = s_gstate.peak_fingers,
                    .cx = cx, .cy = cy,
                    .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                    .dx = dx, .dy = dy,
                    .swipe_dir = dir,
                    .velocity_px_s = vel,
                    .duration_ms = dur,
                    .timestamp_ms = t_ms,
                };
                push_gesture(out_g, g_cnt, max_g, &sg);
            }
        }

        /* 4) Discrete X-finger MULTI_LONG_PRESS */
        if (!s_gstate.pinch_active && !s_gstate.rotate_active &&
            !s_gstate.swipe_fired && !s_gstate.long_fired &&
            !s_gstate.moved_past_slop &&
            (t_ms - s_gstate.chord_start_ms) >= s_gcfg.multi_long_press_ms) {
            s_gstate.long_fired = true;
            cancel_active_pointers_locked(t_ms, out_evs, ev_cnt, max_evs);
            p4_touch_gesture_t lg = {
                .type = P4_GESTURE_MULTI_LONG_PRESS,
                .phase = P4_GESTURE_PHASE_DISCRETE,
                .fingers = s_gstate.peak_fingers,
                .cx = cx, .cy = cy,
                .start_cx = s_gstate.start_cx, .start_cy = s_gstate.start_cy,
                .duration_ms = t_ms - s_gstate.chord_start_ms,
                .timestamp_ms = t_ms,
            };
            push_gesture(out_g, g_cnt, max_g, &lg);
        }
    }

    s_gstate.prev_active = cnt;
}

esp_err_t p4_touch_init(const p4_touch_config_t *cfg)
{
    if (s_inited) return ESP_OK;
    if (cfg) {
        s_cfg = *cfg;
    } else {
        p4_touch_config_t def = P4_TOUCH_CONFIG_DEFAULT();
        if (p4_display_width() > 0 && p4_display_height() > 0) {
            def.screen_w = p4_display_width();
            def.screen_h = p4_display_height();
            /* Scale slop slightly for HD 1280x720 screens */
            if (def.screen_w >= 800) {
                def.move_threshold_px = 4;
                def.tap_slop_px = 28;
            }
        }
        s_cfg = def;
    }

    p4_touch_gesture_config_t gdef = P4_TOUCH_GESTURE_CONFIG_DEFAULT();
    if (s_cfg.screen_w >= 800) {
        gdef.swipe_min_px = 90;
        gdef.pinch_min_px = 28;
        gdef.multi_tap_slop_px = 36;
    }
    s_gcfg = gdef;

    p4_touch_calibration_t cal = P4_TOUCH_CALIB_DEFAULT(s_cfg.screen_w, s_cfg.screen_h);
    s_calib = cal;
    memset(s_slots, 0, sizeof(s_slots));
    memset(&s_gstate, 0, sizeof(s_gstate));
    s_lock = xSemaphoreCreateMutex();
    s_inited = true;
    ESP_LOGI(TAG, "Touch Input Subsystem initialized (%ux%u, max_pts=%d, X-finger gestures enabled)",
             s_cfg.screen_w, s_cfg.screen_h, P4_TOUCH_MAX_POINTS);
    return ESP_OK;
}

void p4_touch_set_calibration(const p4_touch_calibration_t *cal)
{
    if (!cal) return;
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_calib = *cal;
    if (s_lock) xSemaphoreGive(s_lock);
}

void p4_touch_set_gesture_config(const p4_touch_gesture_config_t *gcfg)
{
    if (!gcfg) return;
    if (!s_inited) p4_touch_init(NULL);
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_gcfg = *gcfg;
    if (s_lock) xSemaphoreGive(s_lock);
}

esp_err_t p4_touch_register_source(const p4_touch_source_desc_t *desc)
{
    if (!desc || !desc->poll_fn) return ESP_ERR_INVALID_ARG;
    if (!s_inited) p4_touch_init(NULL);
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_num_sources >= P4_TOUCH_MAX_SOURCES) {
        if (s_lock) xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    touch_source_entry_t *e = &s_sources[s_num_sources++];
    e->desc = *desc;
    if (e->desc.poll_ms == 0) e->desc.poll_ms = 15;
    e->last_poll_ms = 0;
    if (s_lock) xSemaphoreGive(s_lock);
    ESP_LOGI(TAG, "Registered touch source '%s' (type=%d, poll=%ums)",
             desc->name ? desc->name : "custom", (int)desc->type, e->desc.poll_ms);
    return ESP_OK;
}

esp_err_t p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx)
{
    if (!cb) return ESP_ERR_INVALID_ARG;
    if (!s_inited) p4_touch_init(NULL);
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_num_listeners >= P4_TOUCH_MAX_LISTENERS) {
        if (s_lock) xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    s_listeners[s_num_listeners++] = (touch_listener_t){ .cb = cb, .ctx = user_ctx };
    if (s_lock) xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t p4_touch_add_gesture_listener(p4_touch_gesture_cb_t cb, void *user_ctx)
{
    if (!cb) return ESP_ERR_INVALID_ARG;
    if (!s_inited) p4_touch_init(NULL);
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_num_gest_listeners >= P4_TOUCH_MAX_GESTURE_LISTENERS) {
        if (s_lock) xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    s_gest_listeners[s_num_gest_listeners++] = (touch_gesture_listener_t){ .cb = cb, .ctx = user_ctx };
    if (s_lock) xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t p4_touch_bind_gesture(const p4_touch_gesture_binding_t *binding)
{
    if (!binding || !binding->action || binding->type == P4_GESTURE_NONE) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!s_inited) p4_touch_init(NULL);
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    if (s_num_gest_bindings >= P4_TOUCH_MAX_GESTURE_BINDINGS) {
        if (s_lock) xSemaphoreGive(s_lock);
        return ESP_ERR_NO_MEM;
    }
    s_gest_bindings[s_num_gest_bindings++] = *binding;
    if (s_lock) xSemaphoreGive(s_lock);
    return ESP_OK;
}

esp_err_t p4_touch_bind_gestures(const p4_touch_gesture_binding_t *bindings, size_t count)
{
    if (!bindings && count > 0) return ESP_ERR_INVALID_ARG;
    for (size_t i = 0; i < count; i++) {
        esp_err_t err = p4_touch_bind_gesture(&bindings[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

void p4_touch_clear_gesture_bindings(void)
{
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    s_num_gest_bindings = 0;
    if (s_lock) xSemaphoreGive(s_lock);
}

esp_err_t p4_touch_inject_point(p4_touch_source_type_t src,
                                uint8_t pointer_id,
                                int16_t x, int16_t y,
                                float pressure,
                                bool pressed)
{
    if (!s_inited) p4_touch_init(NULL);
    p4_touch_event_t evs[P4_TOUCH_MAX_POINTS + 4];
    p4_touch_gesture_t gests[6];
    size_t n = 0;
    size_t gn = 0;
    uint32_t t = now_ms();

    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    process_point_locked(src, pointer_id, x, y, pressure, pressed, t,
                         evs, &n, P4_TOUCH_MAX_POINTS + 4);
    update_gestures_locked(t, evs, &n, P4_TOUCH_MAX_POINTS + 4, gests, &gn, 6);
    if (s_lock) xSemaphoreGive(s_lock);

    for (size_t i = 0; i < n; i++) emit_event(&evs[i]);
    for (size_t i = 0; i < gn; i++) emit_gesture(&gests[i]);
    return ESP_OK;
}

static esp_err_t inject_raw_with_calib(p4_touch_source_type_t src,
                                       const p4_touch_calibration_t *cal,
                                       const p4_touch_raw_point_t *pts,
                                       size_t count)
{
    if (!s_inited) p4_touch_init(NULL);
    p4_touch_event_t evs[P4_TOUCH_MAX_POINTS * 3];
    p4_touch_gesture_t gests[6];
    size_t n = 0;
    size_t gn = 0;
    uint32_t t = now_ms();
    bool seen[P4_TOUCH_MAX_POINTS] = {0};

    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    const p4_touch_calibration_t *use_cal = cal ? cal : &s_calib;

    for (size_t i = 0; i < count; i++) {
        uint8_t id = pts[i].id;
        if (id >= P4_TOUCH_MAX_POINTS) continue;
        seen[id] = true;
        int16_t sx = 0, sy = 0;
        map_raw_to_screen(use_cal, pts[i].raw_x, pts[i].raw_y, &sx, &sy);
        float p = (float)pts[i].pressure / 4095.0f;
        process_point_locked(src, id, sx, sy, p, pts[i].pressed, t,
                             evs, &n, P4_TOUCH_MAX_POINTS * 3);
    }

    /* Auto-release any slot owned by this source that vanished from the snapshot */
    for (uint8_t id = 0; id < P4_TOUCH_MAX_POINTS; id++) {
        if (!seen[id] && s_slots[id].active && s_slots[id].source == src) {
            process_point_locked(src, id, s_slots[id].x, s_slots[id].y, 0.0f, false, t,
                                 evs, &n, P4_TOUCH_MAX_POINTS * 3);
        }
    }

    update_gestures_locked(t, evs, &n, P4_TOUCH_MAX_POINTS * 3, gests, &gn, 6);
    if (s_lock) xSemaphoreGive(s_lock);

    for (size_t i = 0; i < n; i++) emit_event(&evs[i]);
    for (size_t i = 0; i < gn; i++) emit_gesture(&gests[i]);
    return ESP_OK;
}

esp_err_t p4_touch_inject_raw(p4_touch_source_type_t src,
                              const p4_touch_raw_point_t *pts,
                              size_t count)
{
    return inject_raw_with_calib(src, NULL, pts, count);
}

static void touch_poller_task(void *arg)
{
    (void)arg;
    p4_touch_raw_point_t pts[P4_TOUCH_MAX_POINTS];
    while (1) {
        uint32_t t = now_ms();
        bool any_active = false;
        for (size_t i = 0; i < P4_TOUCH_MAX_POINTS; i++) {
            if (s_slots[i].active) { any_active = true; break; }
        }
        for (size_t i = 0; i < s_num_sources; i++) {
            touch_source_entry_t *e = &s_sources[i];
            /* Adaptive polling: 8 ms (125 Hz) while finger is down, 32 ms (~31 Hz) while idle */
            uint32_t eff_poll = any_active ? e->desc.poll_ms : (e->desc.poll_ms < 32 ? 32 : e->desc.poll_ms);
            if ((t - e->last_poll_ms) >= eff_poll) {
                e->last_poll_ms = t;
                size_t n = e->desc.poll_fn(pts, P4_TOUCH_MAX_POINTS, e->desc.user_ctx);
                if (n > P4_TOUCH_MAX_POINTS) n = P4_TOUCH_MAX_POINTS;
                if (n > 0) any_active = true;
                inject_raw_with_calib(e->desc.type,
                                      e->desc.use_calib ? &e->desc.calib : NULL,
                                      pts, n);
            }
        }
        vTaskDelay(pdMS_TO_TICKS(any_active ? 8 : 24));
    }
}

esp_err_t p4_touch_start_poller(void)
{
    if (!s_inited) p4_touch_init(NULL);
    if (s_poller_started) return ESP_OK;
    s_poller_started = true;
    xTaskCreatePinnedToCore(touch_poller_task, "p4_touch_poll", 8192, NULL, 4, NULL, 0);
    return ESP_OK;
}

bool p4_touch_poll_event(p4_touch_event_t *out_ev)
{
    if (!out_ev || s_q_tail == s_q_head) return false;
    *out_ev = s_ev_q[s_q_tail];
    s_q_tail = (s_q_tail + 1u) % P4_TOUCH_QUEUE_LEN;
    return true;
}

bool p4_touch_poll_gesture(p4_touch_gesture_t *out_g)
{
    if (!out_g || s_gq_tail == s_gq_head) return false;
    *out_g = s_gest_q[s_gq_tail];
    s_gq_tail = (s_gq_tail + 1u) % P4_TOUCH_GESTURE_QUEUE_LEN;
    return true;
}

bool p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y)
{
    if (pointer_id >= P4_TOUCH_MAX_POINTS) return false;
    bool act = s_slots[pointer_id].active;
    if (out_x) *out_x = s_slots[pointer_id].x;
    if (out_y) *out_y = s_slots[pointer_id].y;
    return act;
}

uint8_t p4_touch_active_count(void)
{
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    uint8_t c = count_active_locked();
    if (s_lock) xSemaphoreGive(s_lock);
    return c;
}

size_t p4_touch_get_active_points(p4_touch_point_t *out_pts, size_t max_pts)
{
    if (!out_pts || max_pts == 0) return 0;
    size_t written = 0;
    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    for (uint8_t id = 0; id < P4_TOUCH_MAX_POINTS && written < max_pts; id++) {
        if (s_slots[id].active) {
            out_pts[written++] = (p4_touch_point_t){
                .pointer_id = id,
                .x          = s_slots[id].x,
                .y          = s_slots[id].y,
                .start_x    = s_slots[id].start_x,
                .start_y    = s_slots[id].start_y,
                .pressure   = s_slots[id].pressure,
                .down_ms    = s_slots[id].down_ms,
            };
        }
    }
    if (s_lock) xSemaphoreGive(s_lock);
    return written;
}
