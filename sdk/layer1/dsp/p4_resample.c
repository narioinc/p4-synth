#include "p4synth/p4_resample.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include <string.h>
#include <math.h>

esp_err_t p4_resample_init(p4_resample_t *r, float sample_rate, float max_seconds)
{
    if (!r || sample_rate < 8000.0f || max_seconds < 0.2f) return ESP_ERR_INVALID_ARG;
    memset(r, 0, sizeof(*r));
    uint32_t frames = (uint32_t)(sample_rate * max_seconds);
    if (frames < 1024U) frames = 1024U;

    size_t bytes = (size_t)frames * sizeof(float);
    r->buf = (float *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!r->buf) {
        r->buf = (float *)heap_caps_calloc(1, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!r->buf) return ESP_ERR_NO_MEM;
    r->max_frames = frames;
    r->state = P4_RESAMP_IDLE;
    return ESP_OK;
}

void p4_resample_free(p4_resample_t *r)
{
    if (!r) return;
    if (r->buf) {
        heap_caps_free(r->buf);
        r->buf = NULL;
    }
    r->max_frames = 0;
    r->captured_frames = 0;
    r->state = P4_RESAMP_IDLE;
}

void p4_resample_start(p4_resample_t *r, float threshold)
{
    if (!r || !r->buf || r->max_frames == 0) return;
    r->captured_frames = 0;
    r->threshold = threshold;
    r->state = (threshold > 0.0f) ? P4_RESAMP_ARMED : P4_RESAMP_RECORDING;
}

void p4_resample_stop(p4_resample_t *r)
{
    if (!r) return;
    if (r->state == P4_RESAMP_RECORDING || r->state == P4_RESAMP_ARMED) {
        r->state = (r->captured_frames > 256U) ? P4_RESAMP_DONE : P4_RESAMP_IDLE;
    }
}

void IRAM_ATTR p4_resample_push(p4_resample_t *r, const float *left, const float *right, uint32_t frames)
{
    if (!r || !r->buf || !left || !right) return;
    p4_resample_state_t st = r->state;
    if (st != P4_RESAMP_ARMED && st != P4_RESAMP_RECORDING) return;

    for (uint32_t n = 0; n < frames; n++) {
        float m = 0.5f * (left[n] + right[n]);
        if (st == P4_RESAMP_ARMED) {
            if (fabsf(m) >= r->threshold) {
                st = P4_RESAMP_RECORDING;
                r->state = P4_RESAMP_RECORDING;
            } else {
                continue;
            }
        }
        uint32_t pos = r->captured_frames;
        if (pos < r->max_frames) {
            r->buf[pos] = m;
            r->captured_frames = pos + 1U;
        } else {
            r->state = P4_RESAMP_DONE;
            break;
        }
    }
}

float p4_resample_progress(const p4_resample_t *r)
{
    if (!r || r->max_frames == 0) return 0.0f;
    return (float)r->captured_frames / (float)r->max_frames;
}
