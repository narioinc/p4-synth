#include "p4synth/p4_granular.h"
#include "p4synth/p4_fastmath.h"
#include "esp_heap_caps.h"
#include <string.h>
#include <math.h>

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float xorshift_unit(uint32_t *state)
{
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (float)(x & 0x00FFFFFFU) * (1.0f / 16777216.0f);
}

static inline float eval_window(p4_grain_window_t win, float u)
{
    switch (win) {
    case P4_GRAIN_WIN_TUKEY:
        if (u < 0.25f) return 0.5f * (1.0f - p4_fast_sin_turns(0.25f + u * 2.0f));
        if (u > 0.75f) return 0.5f * (1.0f - p4_fast_sin_turns(0.25f + (1.0f - u) * 2.0f));
        return 1.0f;
    case P4_GRAIN_WIN_TRIANGLE:
        return (u < 0.5f) ? (2.0f * u) : (2.0f * (1.0f - u));
    case P4_GRAIN_WIN_EXP_DECAY:
        if (u < 0.05f) return u * 20.0f;
        return expf(-5.0f * (u - 0.05f));
    case P4_GRAIN_WIN_HANN:
    default:
        /* 0.5 * (1 - cos(2*pi*u)) == 0.5 * (1 - sin(2*pi*(u + 0.25))) */
        return 0.5f * (1.0f - p4_fast_sin_turns(u + 0.25f));
    }
}

esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds)
{
    if (!g || sample_rate < 8000.0f || max_seconds < 0.1f) {
        return ESP_ERR_INVALID_ARG;
    }
    memset(g, 0, sizeof(*g));
    g->sample_rate = sample_rate;
    uint32_t frames = (uint32_t)(sample_rate * max_seconds);
    if (frames < 1024U) frames = 1024U;

    size_t bytes = (size_t)frames * sizeof(int16_t);
    g->buf = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g->buf) {
        g->buf = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    }
    if (!g->buf) {
        return ESP_ERR_NO_MEM;
    }
    g->buf_frames = frames;
    g->rng_state = 0x5EED1234U;

    p4_granular_params_t def = {
        .position = 0.25f,
        .grain_ms = 80.0f,
        .density_hz = 18.0f,
        .pitch_semitones = 0.0f,
        .pitch_jitter = 0.0f,
        .spray = 0.08f,
        .stereo_spread = 0.65f,
        .reverse_prob = 0.0f,
        .feedback = 0.20f,
        .mix = 0.5f,
        .window = P4_GRAIN_WIN_HANN,
        .freeze = false,
    };
    g->params = def;
    return ESP_OK;
}

void p4_granular_free(p4_granular_t *g)
{
    if (!g) return;
    if (g->buf) {
        heap_caps_free(g->buf);
        g->buf = NULL;
    }
    g->buf_frames = 0;
}

void p4_granular_reset(p4_granular_t *g)
{
    if (!g) return;
    if (g->buf && g->buf_frames > 0) {
        memset(g->buf, 0, (size_t)g->buf_frames * sizeof(int16_t));
    }
    memset(g->grains, 0, sizeof(g->grains));
    g->write_pos = 0;
    g->spawn_accum = 0.0f;
    g->fb_l = 0.0f;
}

void p4_granular_load_pcm(p4_granular_t *g, const int16_t *pcm, uint32_t num_frames)
{
    if (!g || !g->buf || !pcm || num_frames == 0) return;
    uint32_t n = (num_frames < g->buf_frames) ? num_frames : g->buf_frames;
    memset(g->buf, 0, (size_t)g->buf_frames * sizeof(int16_t));
    memcpy(g->buf, pcm, (size_t)n * sizeof(int16_t));
    g->write_pos = n % g->buf_frames;
    g->params.freeze = true;
}

void p4_granular_set_params(p4_granular_t *g, const p4_granular_params_t *params)
{
    if (!g || !params) return;
    p4_granular_params_t p = *params;
    p.position        = clampf(p.position, 0.0f, 1.0f);
    p.grain_ms        = clampf(p.grain_ms, 5.0f, 500.0f);
    p.density_hz      = clampf(p.density_hz, 0.5f, 80.0f);
    p.pitch_semitones = clampf(p.pitch_semitones, -24.0f, 24.0f);
    p.pitch_jitter    = clampf(p.pitch_jitter, 0.0f, 12.0f);
    p.spray           = clampf(p.spray, 0.0f, 1.0f);
    p.stereo_spread   = clampf(p.stereo_spread, 0.0f, 1.0f);
    p.reverse_prob    = clampf(p.reverse_prob, 0.0f, 1.0f);
    p.feedback        = clampf(p.feedback, 0.0f, 0.85f);
    p.mix             = clampf(p.mix, 0.0f, 1.0f);
    g->params = p;
}

static void spawn_grain(p4_granular_t *g)
{
    int slot = -1;
    float best_phase = -1.0f;
    for (int i = 0; i < P4_GRANULAR_MAX_GRAINS; i++) {
        if (!g->grains[i].active) {
            slot = i;
            break;
        }
        if (g->grains[i].env_phase > best_phase) {
            best_phase = g->grains[i].env_phase;
            slot = i;
        }
    }
    if (slot < 0) return;

    const p4_granular_params_t *p = &g->params;
    float r_pos = xorshift_unit(&g->rng_state);
    float r_pit = xorshift_unit(&g->rng_state) * 2.0f - 1.0f;
    float r_pan = xorshift_unit(&g->rng_state) * 2.0f - 1.0f;
    float r_rev = xorshift_unit(&g->rng_state);

    float grain_len = (p->grain_ms * 0.001f) * g->sample_rate;
    if (grain_len < 64.0f) grain_len = 64.0f;

    float semi = p->pitch_semitones + r_pit * p->pitch_jitter;
    float rate = powf(2.0f, semi * (1.0f / 12.0f));
    if (r_rev < p->reverse_prob) {
        rate = -rate;
    }

    float offset_norm = clampf(p->position + (r_pos - 0.5f) * p->spray, 0.0f, 0.999f);
    float delay_frames = offset_norm * (float)(g->buf_frames - 1U);
    float start_pos = (float)g->write_pos - delay_frames;
    while (start_pos < 0.0f) start_pos += (float)g->buf_frames;
    while (start_pos >= (float)g->buf_frames) start_pos -= (float)g->buf_frames;

    float pan = 0.5f + 0.5f * r_pan * p->stereo_spread; /* [0..1] */
    float pan_l = p4_fast_sin_turns(0.25f * (1.0f - pan));
    float pan_r = p4_fast_sin_turns(0.25f * pan);

    p4_grain_voice_t *v = &g->grains[slot];
    v->active    = true;
    v->read_pos  = start_pos;
    v->read_inc  = rate;
    v->env_phase = 0.0f;
    v->env_inc   = 1.0f / grain_len;
    v->pan_l     = pan_l;
    v->pan_r     = pan_r;
}

void p4_granular_process(p4_granular_t *g,
                         const float *in_l, const float *in_r,
                         float *out_l, float *out_r,
                         uint32_t frames)
{
    if (!g || !g->buf || g->buf_frames == 0 || !out_l || !out_r) return;

    const p4_granular_params_t *p = &g->params;
    const float spawn_step = p->density_hz / g->sample_rate;
    const float bf = (float)g->buf_frames;
    const float inv_i16 = 1.0f / 32768.0f;
    const float dry_g = 1.0f - p->mix;
    const float wet_g = p->mix * 0.45f; /* headroom scaling for overlapping grains */

    for (uint32_t n = 0; n < frames; n++) {
        float dl = in_l ? in_l[n] : 0.0f;
        float dr = in_r ? in_r[n] : dl;

        if (!p->freeze) {
            float mono = 0.5f * (dl + dr) + g->fb_l * p->feedback;
            mono = p4_fast_tanhf(mono);
            int32_t s16 = (int32_t)(mono * 32767.0f);
            if (s16 > 32767) s16 = 32767;
            if (s16 < -32768) s16 = -32768;
            g->buf[g->write_pos] = (int16_t)s16;
            if (++g->write_pos >= g->buf_frames) g->write_pos = 0;
        }

        g->spawn_accum += spawn_step;
        if (g->spawn_accum >= 1.0f) {
            g->spawn_accum -= 1.0f;
            spawn_grain(g);
        }

        float acc_l = 0.0f;
        float acc_r = 0.0f;
        for (int i = 0; i < P4_GRANULAR_MAX_GRAINS; i++) {
            p4_grain_voice_t *v = &g->grains[i];
            if (!v->active) continue;

            uint32_t i0 = (uint32_t)v->read_pos;
            uint32_t i1 = i0 + 1U;
            if (i1 >= g->buf_frames) i1 = 0;
            float frac = v->read_pos - (float)i0;

            float s0 = (float)g->buf[i0] * inv_i16;
            float s1 = (float)g->buf[i1] * inv_i16;
            float samp = s0 + frac * (s1 - s0);
            float win = eval_window(p->window, v->env_phase);
            float w = samp * win;

            acc_l += w * v->pan_l;
            acc_r += w * v->pan_r;

            v->read_pos += v->read_inc;
            if (v->read_pos < 0.0f) v->read_pos += bf;
            else if (v->read_pos >= bf) v->read_pos -= bf;

            v->env_phase += v->env_inc;
            if (v->env_phase >= 1.0f) {
                v->active = false;
            }
        }

        g->fb_l = 0.5f * (acc_l + acc_r) * 0.45f;
        out_l[n] = dl * dry_g + acc_l * wet_g;
        out_r[n] = dr * dry_g + acc_r * wet_g;
    }
}
