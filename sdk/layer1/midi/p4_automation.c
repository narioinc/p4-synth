#include "p4synth/p4_automation.h"
#include <string.h>

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

static void snapshot_undo(p4_auto_lane_t *l)
{
    l->undo_mask = l->lock_mask;
    memcpy(l->undo_values, l->values, sizeof(l->values));
}

void p4_auto_init(p4_automation_t *a)
{
    if (!a) return;
    memset(a, 0, sizeof(*a));
}

int p4_auto_add_lane(p4_automation_t *a, uint16_t param_id, uint8_t length, float base_value, bool smooth)
{
    if (!a || a->num_lanes >= P4_AUTO_MAX_LANES) return -1;
    if (length < 1) length = 1;
    if (length > P4_AUTO_MAX_STEPS) length = P4_AUTO_MAX_STEPS;

    int idx = (int)a->num_lanes++;
    p4_auto_lane_t *l = &a->lanes[idx];
    memset(l, 0, sizeof(*l));
    l->param_id   = param_id;
    l->length     = length;
    l->smooth     = smooth;
    l->base_value = clamp01(base_value);
    return idx;
}

void p4_auto_set_lock(p4_automation_t *a, int lane_idx, uint8_t step, float value)
{
    if (!a || lane_idx < 0 || lane_idx >= (int)a->num_lanes) return;
    p4_auto_lane_t *l = &a->lanes[lane_idx];
    step %= l->length;
    snapshot_undo(l);
    l->lock_mask |= (1ULL << step);
    l->values[step] = clamp01(value);
}

void p4_auto_clear_lock(p4_automation_t *a, int lane_idx, uint8_t step)
{
    if (!a || lane_idx < 0 || lane_idx >= (int)a->num_lanes) return;
    p4_auto_lane_t *l = &a->lanes[lane_idx];
    step %= l->length;
    snapshot_undo(l);
    l->lock_mask &= ~(1ULL << step);
}

void p4_auto_clear_lane(p4_automation_t *a, int lane_idx)
{
    if (!a || lane_idx < 0 || lane_idx >= (int)a->num_lanes) return;
    p4_auto_lane_t *l = &a->lanes[lane_idx];
    snapshot_undo(l);
    l->lock_mask = 0ULL;
}

void p4_auto_undo_lane(p4_automation_t *a, int lane_idx)
{
    if (!a || lane_idx < 0 || lane_idx >= (int)a->num_lanes) return;
    p4_auto_lane_t *l = &a->lanes[lane_idx];
    uint64_t tmp_mask = l->lock_mask;
    l->lock_mask = l->undo_mask;
    l->undo_mask = tmp_mask;
    for (int i = 0; i < P4_AUTO_MAX_STEPS; i++) {
        float t = l->values[i];
        l->values[i] = l->undo_values[i];
        l->undo_values[i] = t;
    }
}

void p4_auto_record_live(p4_automation_t *a, uint16_t param_id, uint8_t current_step, float value)
{
    if (!a) return;
    value = clamp01(value);
    for (int i = 0; i < (int)a->num_lanes; i++) {
        p4_auto_lane_t *l = &a->lanes[i];
        if (l->param_id != param_id) continue;
        if (a->record_armed) {
            uint8_t s = current_step % l->length;
            l->lock_mask |= (1ULL << s);
            l->values[s] = value;
        } else {
            l->base_value = value;
        }
    }
}

float p4_auto_eval(const p4_automation_t *a, int lane_idx, uint8_t step, float step_frac)
{
    if (!a || lane_idx < 0 || lane_idx >= (int)a->num_lanes) return 0.0f;
    const p4_auto_lane_t *l = &a->lanes[lane_idx];
    if (l->muted || l->lock_mask == 0ULL) return l->base_value;

    uint8_t s = step % l->length;
    if (!l->smooth) {
        return (l->lock_mask & (1ULL << s)) ? l->values[s] : l->base_value;
    }

    /* Smooth mode: locate previous (or current) locked step and next locked step */
    int prev_dist = 0;
    int prev_step = -1;
    for (int d = 0; d < (int)l->length; d++) {
        int cand = ((int)s - d + (int)l->length) % (int)l->length;
        if (l->lock_mask & (1ULL << cand)) {
            prev_step = cand;
            prev_dist = d;
            break;
        }
    }
    if (prev_step < 0) return l->base_value;

    int next_dist = 0;
    int next_step = -1;
    for (int d = 1; d <= (int)l->length; d++) {
        int cand = ((int)s + d) % (int)l->length;
        if (l->lock_mask & (1ULL << cand)) {
            next_step = cand;
            next_dist = d;
            break;
        }
    }
    if (next_step < 0 || next_step == prev_step) return l->values[prev_step];

    float span = (float)(prev_dist + next_dist);
    float pos  = (float)prev_dist + clamp01(step_frac);
    float t    = clamp01(pos / span);
    return l->values[prev_step] + t * (l->values[next_step] - l->values[prev_step]);
}
