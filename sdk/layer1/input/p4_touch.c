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

#define P4_TOUCH_QUEUE_LEN 32

typedef struct {
    bool     active;
    int16_t  x;
    int16_t  y;
    int16_t  start_x;
    int16_t  start_y;
    float    fx;         /* 1-Euro filtered X */
    float    fy;         /* 1-Euro filtered Y */
    float    dx_hat;     /* 1-Euro filtered dX/dt */
    float    dy_hat;     /* 1-Euro filtered dY/dt */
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
    p4_touch_source_desc_t desc;
    uint32_t               last_poll_ms;
} touch_source_entry_t;

static p4_touch_config_t      s_cfg = P4_TOUCH_CONFIG_DEFAULT();
static p4_touch_calibration_t s_calib = P4_TOUCH_CALIB_DEFAULT(240, 240);
static touch_slot_t           s_slots[P4_TOUCH_MAX_POINTS];
static touch_source_entry_t   s_sources[P4_TOUCH_MAX_SOURCES];
static size_t                 s_num_sources = 0;
static touch_listener_t       s_listeners[P4_TOUCH_MAX_LISTENERS];
static size_t                 s_num_listeners = 0;

static p4_touch_event_t       s_ev_q[P4_TOUCH_QUEUE_LEN];
static volatile uint32_t      s_q_head = 0;
static volatile uint32_t      s_q_tail = 0;

static SemaphoreHandle_t      s_lock = NULL;
static bool                   s_inited = false;
static bool                   s_poller_started = false;

static inline uint32_t now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000LL);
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
        sl->x = sl->start_x = x;
        sl->y = sl->start_y = y;
        sl->fx = (float)x;
        sl->fy = (float)y;
        sl->dx_hat = 0.0f;
        sl->dy_hat = 0.0f;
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
                .x = x, .y = y,
                .dx = 0, .dy = 0,
                .start_x = x, .start_y = y,
                .pressure = pressure > 0.0f ? pressure : 1.0f,
                .timestamp_ms = t_ms,
            };
        }
    } else if (pressed && sl->active) {
        /* 1-Euro adaptive low-pass filter: rock-solid when finger holds still, zero lag on fast sweeps */
        float dt = (float)(t_ms - sl->last_ms) * 0.001f;
        if (dt < 0.004f) dt = 0.008f;
        if (dt > 0.100f) dt = 0.100f;
        sl->last_ms = t_ms;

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
            if (*out_count < max_evs) {
                out_evs[(*out_count)++] = (p4_touch_event_t){
                    .type = P4_TOUCH_MOVE,
                    .source = src,
                    .pointer_id = id,
                    .x = filt_x, .y = filt_y,
                    .dx = dx, .dy = dy,
                    .start_x = sl->start_x, .start_y = sl->start_y,
                    .pressure = pressure > 0.0f ? pressure : 1.0f,
                    .timestamp_ms = t_ms,
                };
            }
        }
        if (!sl->long_fired && !sl->moved_past_slop &&
            (t_ms - sl->down_ms) >= s_cfg.long_press_ms) {
            sl->long_fired = true;
            if (*out_count < max_evs) {
                out_evs[(*out_count)++] = (p4_touch_event_t){
                    .type = P4_TOUCH_LONG_PRESS,
                    .source = src,
                    .pointer_id = id,
                    .x = sl->x, .y = sl->y,
                    .dx = 0, .dy = 0,
                    .start_x = sl->start_x, .start_y = sl->start_y,
                    .pressure = pressure > 0.0f ? pressure : 1.0f,
                    .timestamp_ms = t_ms,
                };
            }
        }
    } else if (!pressed && sl->active) {
        bool is_tap = !sl->moved_past_slop && !sl->long_fired &&
                      (t_ms - sl->down_ms) <= s_cfg.tap_max_ms;
        int16_t ux = x;
        int16_t uy = y;
        int16_t start_x = sl->start_x;
        int16_t start_y = sl->start_y;
        sl->active = false;

        if (*out_count < max_evs) {
            out_evs[(*out_count)++] = (p4_touch_event_t){
                .type = P4_TOUCH_UP,
                .source = src,
                .pointer_id = id,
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
                .x = ux, .y = uy,
                .dx = 0, .dy = 0,
                .start_x = start_x, .start_y = start_y,
                .pressure = 0.0f,
                .timestamp_ms = t_ms,
            };
        }
    }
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
    p4_touch_calibration_t cal = P4_TOUCH_CALIB_DEFAULT(s_cfg.screen_w, s_cfg.screen_h);
    s_calib = cal;
    memset(s_slots, 0, sizeof(s_slots));
    s_lock = xSemaphoreCreateMutex();
    s_inited = true;
    ESP_LOGI(TAG, "Touch Input Subsystem initialized (%ux%u, max_pts=%d)",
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

esp_err_t p4_touch_inject_point(p4_touch_source_type_t src,
                                uint8_t pointer_id,
                                int16_t x, int16_t y,
                                float pressure,
                                bool pressed)
{
    if (!s_inited) p4_touch_init(NULL);
    p4_touch_event_t evs[4];
    size_t n = 0;
    uint32_t t = now_ms();

    if (s_lock) xSemaphoreTake(s_lock, portMAX_DELAY);
    process_point_locked(src, pointer_id, x, y, pressure, pressed, t, evs, &n, 4);
    if (s_lock) xSemaphoreGive(s_lock);

    for (size_t i = 0; i < n; i++) emit_event(&evs[i]);
    return ESP_OK;
}

static esp_err_t inject_raw_with_calib(p4_touch_source_type_t src,
                                       const p4_touch_calibration_t *cal,
                                       const p4_touch_raw_point_t *pts,
                                       size_t count)
{
    if (!s_inited) p4_touch_init(NULL);
    p4_touch_event_t evs[P4_TOUCH_MAX_POINTS * 2];
    size_t n = 0;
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
                             evs, &n, P4_TOUCH_MAX_POINTS * 2);
    }

    /* Auto-release any slot owned by this source that vanished from the snapshot */
    for (uint8_t id = 0; id < P4_TOUCH_MAX_POINTS; id++) {
        if (!seen[id] && s_slots[id].active && s_slots[id].source == src) {
            process_point_locked(src, id, s_slots[id].x, s_slots[id].y, 0.0f, false, t,
                                 evs, &n, P4_TOUCH_MAX_POINTS * 2);
        }
    }
    if (s_lock) xSemaphoreGive(s_lock);

    for (size_t i = 0; i < n; i++) emit_event(&evs[i]);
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
    xTaskCreatePinnedToCore(touch_poller_task, "p4_touch_poll", 3072, NULL, 4, NULL, 0);
    return ESP_OK;
}

bool p4_touch_poll_event(p4_touch_event_t *out_ev)
{
    if (!out_ev || s_q_tail == s_q_head) return false;
    *out_ev = s_ev_q[s_q_tail];
    s_q_tail = (s_q_tail + 1u) % P4_TOUCH_QUEUE_LEN;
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
