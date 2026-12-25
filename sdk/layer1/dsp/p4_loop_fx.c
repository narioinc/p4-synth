#include "p4synth/p4_loop_fx.h"
#include "esp_heap_caps.h"
#include <string.h>
#include <math.h>

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

bool p4_loop_fx_init(p4_loop_fx_t *fx, float sample_rate)
{
    if (!fx) return false;
    memset(fx, 0, sizeof(*fx));
    fx->sample_rate = (sample_rate > 8000.0f) ? sample_rate : 48000.0f;
    fx->bpm         = 120.0f;
    fx->tape_speed  = 1.0f;
    fx->pp_dir      = 1;

    size_t bytes = (size_t)P4_STUTTER_BUF_FRAMES * sizeof(float);
    fx->stut_l = (float *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    fx->stut_r = (float *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fx->stut_l || !fx->stut_r) {
        p4_loop_fx_free(fx);
        return false;
    }
    return true;
}

void p4_loop_fx_free(p4_loop_fx_t *fx)
{
    if (!fx) return;
    if (fx->stut_l) { heap_caps_free(fx->stut_l); fx->stut_l = NULL; }
    if (fx->stut_r) { heap_caps_free(fx->stut_r); fx->stut_r = NULL; }
}

void p4_loop_fx_set_bpm(p4_loop_fx_t *fx, float bpm)
{
    if (!fx) return;
    fx->bpm = clampf(bpm, 40.0f, 240.0f);
}

void p4_loop_fx_set_stutter(p4_loop_fx_t *fx, p4_stutter_div_t div)
{
    if (!fx) return;
    fx->stutter_div = div;
    if (div == P4_STUTTER_OFF) {
        fx->stutter_active = false;
        return;
    }
    static const float mults[6] = { 1.0f, 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f };
    float beat_sec = 60.0f / fx->bpm;
    uint32_t len = (uint32_t)(beat_sec * mults[(int)div % 6] * fx->sample_rate);
    if (len < 128U) len = 128U;
    if (len >= P4_STUTTER_BUF_FRAMES) len = P4_STUTTER_BUF_FRAMES - 1U;

    if (!fx->stutter_active) {
        fx->stut_rd = (fx->stut_wr + P4_STUTTER_BUF_FRAMES - len) % P4_STUTTER_BUF_FRAMES;
    }
    fx->stut_len = len;
    fx->stutter_active = true;
}

void p4_loop_fx_set_tape_stop(p4_loop_fx_t *fx, bool engage, float brake_ms)
{
    if (!fx) return;
    if (brake_ms < 40.0f) brake_ms = 40.0f;
    if (brake_ms > 2000.0f) brake_ms = 2000.0f;
    fx->tape_brake_rate = 1.0f / ((brake_ms * 0.001f) * fx->sample_rate);
    if (engage && !fx->tape_stop) {
        fx->tape_read_pos = (double)((fx->stut_wr + P4_STUTTER_BUF_FRAMES - 64U) % P4_STUTTER_BUF_FRAMES);
    }
    fx->tape_stop = engage;
}

void p4_loop_fx_set_scrub(p4_loop_fx_t *fx, bool active, float norm_pos)
{
    if (!fx) return;
    fx->scrub_target = clampf(norm_pos, 0.0f, 0.999f);
    if (active && !fx->scrub_active) {
        fx->scrub_pos = fx->scrub_target;
        fx->scrub_vel = 0.0f;
    }
    fx->scrub_active = active;
}

void p4_loop_fx_render_scrub_add(p4_loop_fx_t *fx, const float *pcm, uint32_t num_frames,
                                 float *out_l, float *out_r, uint32_t frames)
{
    if (!fx || !pcm || num_frames < 4 || !out_l || !out_r) return;
    if (!fx->scrub_active && !fx->ping_pong) return;

    for (uint32_t n = 0; n < frames; n++) {
        if (fx->scrub_active) {
            /* Critically-damped spring inertia toward finger position */
            float err = fx->scrub_target - fx->scrub_pos;
            fx->scrub_vel = fx->scrub_vel * 0.992f + err * 0.00018f;
            fx->scrub_pos = clampf(fx->scrub_pos + fx->scrub_vel, 0.0f, 0.999f);
        } else if (fx->ping_pong) {
            float step = (1.0f / (float)num_frames) * (float)fx->pp_dir;
            fx->scrub_pos += step;
            if (fx->scrub_pos >= 0.999f) { fx->scrub_pos = 0.999f; fx->pp_dir = -1; }
            if (fx->scrub_pos <= 0.0f)   { fx->scrub_pos = 0.0f;   fx->pp_dir =  1; }
        }
        double p = (double)fx->scrub_pos * (double)(num_frames - 2U);
        uint32_t idx = (uint32_t)p;
        float frac = (float)(p - (double)idx);
        float s = pcm[idx] + frac * (pcm[idx + 1U] - pcm[idx]);
        out_l[n] += s;
        out_r[n] += s;
    }
}

void p4_loop_fx_process_bus(p4_loop_fx_t *fx, float *left, float *right, uint32_t frames)
{
    if (!fx || !fx->stut_l || !fx->stut_r || !left || !right) return;

    for (uint32_t n = 0; n < frames; n++) {
        /* Always capture into ring unless actively stuttering or tape-stopped */
        if (!fx->stutter_active && !fx->tape_stop) {
            fx->stut_l[fx->stut_wr] = left[n];
            fx->stut_r[fx->stut_wr] = right[n];
            if (++fx->stut_wr >= P4_STUTTER_BUF_FRAMES) fx->stut_wr = 0;
        }

        if (fx->stutter_active && fx->stut_len > 0) {
            uint32_t base = (fx->stut_wr + P4_STUTTER_BUF_FRAMES - fx->stut_len) % P4_STUTTER_BUF_FRAMES;
            uint32_t idx  = (base + fx->stut_rd) % P4_STUTTER_BUF_FRAMES;
            left[n]  = fx->stut_l[idx];
            right[n] = fx->stut_r[idx];
            if (++fx->stut_rd >= fx->stut_len) fx->stut_rd = 0;
        }

        if (fx->tape_stop) {
            if (fx->tape_speed > 0.0f) {
                fx->tape_speed -= fx->tape_brake_rate;
                if (fx->tape_speed < 0.0f) fx->tape_speed = 0.0f;
            }
            if (fx->tape_speed <= 0.002f) {
                left[n]  = 0.0f;
                right[n] = 0.0f;
            } else {
                uint32_t i0 = (uint32_t)fx->tape_read_pos % P4_STUTTER_BUF_FRAMES;
                uint32_t i1 = (i0 + 1U) % P4_STUTTER_BUF_FRAMES;
                float frac = (float)(fx->tape_read_pos - floor(fx->tape_read_pos));
                left[n]  = (fx->stut_l[i0] + frac * (fx->stut_l[i1] - fx->stut_l[i0])) * fx->tape_speed;
                right[n] = (fx->stut_r[i0] + frac * (fx->stut_r[i1] - fx->stut_r[i0])) * fx->tape_speed;
                fx->tape_read_pos += (double)fx->tape_speed;
                if (fx->tape_read_pos >= (double)P4_STUTTER_BUF_FRAMES) {
                    fx->tape_read_pos -= (double)P4_STUTTER_BUF_FRAMES;
                }
            }
        } else if (fx->tape_speed < 1.0f) {
            fx->tape_speed += fx->tape_brake_rate * 2.5f;
            if (fx->tape_speed > 1.0f) fx->tape_speed = 1.0f;
            left[n]  *= fx->tape_speed;
            right[n] *= fx->tape_speed;
        }
    }
}
