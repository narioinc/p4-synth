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
    if (x == 0) x = 0x5EED1234U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (float)(x & 0x00FFFFFFU) * (1.0f / 16777216.0f);
}

static float quantize_semitones(float semi, p4_grain_scale_t scale)
{
    if (scale == P4_GRAIN_SCALE_OFF) return semi;
    if (scale == P4_GRAIN_SCALE_CHROM) return roundf(semi);

    static const int8_t oct_t[]   = { 0 };
    static const int8_t fifth_t[] = { 0, 7 };
    static const int8_t mpent_t[] = { 0, 3, 5, 7, 10 };
    static const int8_t maj_t[]   = { 0, 2, 4, 5, 7, 9, 11 };
    static const int8_t dor_t[]   = { 0, 2, 3, 5, 7, 9, 10 };
    static const int8_t lyd_t[]   = { 0, 2, 4, 6, 7, 9, 11 };

    const int8_t *tbl = maj_t;
    int len = 7;
    switch (scale) {
    case P4_GRAIN_SCALE_OCTAVES:  tbl = oct_t;   len = 1; break;
    case P4_GRAIN_SCALE_FIFTHS:   tbl = fifth_t; len = 2; break;
    case P4_GRAIN_SCALE_MIN_PENT: tbl = mpent_t; len = 5; break;
    case P4_GRAIN_SCALE_MAJOR:    tbl = maj_t;   len = 7; break;
    case P4_GRAIN_SCALE_DORIAN:   tbl = dor_t;   len = 7; break;
    case P4_GRAIN_SCALE_LYDIAN:   tbl = lyd_t;   len = 7; break;
    default: return roundf(semi);
    }

    int isemi = (int)roundf(semi);
    int oct = (isemi >= 0) ? (isemi / 12) : ((isemi - 11) / 12);
    int deg = isemi - oct * 12;

    int best = tbl[0];
    int best_d = 99;
    for (int i = 0; i < len; i++) {
        int d = abs(deg - tbl[i]);
        if (d < best_d) { best_d = d; best = tbl[i]; }
    }
    if (abs(deg - 12) < best_d) {
        best = 12;
    }
    return (float)(oct * 12 + best);
}

static inline float eval_window(p4_grain_window_t win, float u, float tilt)
{
    /* Apply continuous tilt/skew warping (tilt=0.5 -> symmetric) */
    if (tilt > 0.04f && tilt < 0.96f && fabsf(tilt - 0.5f) > 0.01f) {
        if (u < tilt) u = 0.5f * (u / tilt);
        else          u = 0.5f + 0.5f * ((u - tilt) / (1.0f - tilt));
    }

    switch (win) {
    case P4_GRAIN_WIN_TUKEY:
        if (u < 0.25f) return 0.5f * (1.0f - p4_fast_sin_turns(0.25f + u * 2.0f));
        if (u > 0.75f) return 0.5f * (1.0f - p4_fast_sin_turns(0.25f + (1.0f - u) * 2.0f));
        return 1.0f;
    case P4_GRAIN_WIN_TRIANGLE:
        return (u < 0.5f) ? (2.0f * u) : (2.0f * (1.0f - u));
    case P4_GRAIN_WIN_EXP_DECAY:
        if (u < 0.04f) return u * 25.0f;
        return expf(-5.2f * (u - 0.04f));
    case P4_GRAIN_WIN_GAUSSIAN: {
        float x = (u - 0.5f) * 4.2f;
        return expf(-0.5f * x * x);
    }
    case P4_GRAIN_WIN_REV_EXP:
        if (u > 0.96f) return (1.0f - u) * 25.0f;
        return expf(-5.2f * (0.96f - u));
    case P4_GRAIN_WIN_HANN:
    default:
        return 0.5f * (1.0f - p4_fast_sin_turns(u + 0.25f));
    }
}

static esp_err_t init_common(p4_granular_t *g, float sample_rate, float max_seconds, bool stereo)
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
    if (!g->buf) return ESP_ERR_NO_MEM;

    if (stereo) {
        g->buf_r = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!g->buf_r) {
            g->buf_r = (int16_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (!g->buf_r) {
            heap_caps_free(g->buf);
            g->buf = NULL;
            return ESP_ERR_NO_MEM;
        }
    }

    g->buf_frames     = frames;
    g->content_frames = frames;
    g->rng_state      = 0x5EED1234U;
    g->scan_pos       = 0.25f;

    p4_granular_params_t def = {
        .position        = 0.25f,
        .grain_ms        = 80.0f,
        .density_hz      = 18.0f,
        .pitch_semitones = 0.0f,
        .pitch_jitter    = 0.0f,
        .spray           = 0.08f,
        .stereo_spread   = 0.65f,
        .reverse_prob    = 0.0f,
        .feedback        = 0.20f,
        .mix             = 0.5f,
        .window          = P4_GRAIN_WIN_HANN,
        .freeze          = false,
        .window_tilt     = 0.5f,
        .scale           = P4_GRAIN_SCALE_OFF,
        .octave_prob     = 0.0f,
        .loop_start      = 0.0f,
        .loop_end        = 1.0f,
        .scan_speed      = 0.0f,
        .overdub_mix     = 0.0f,
    };
    g->params = def;
    return ESP_OK;
}

esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds)
{
    return init_common(g, sample_rate, max_seconds, false);
}

esp_err_t p4_granular_init_stereo(p4_granular_t *g, float sample_rate, float max_seconds)
{
    return init_common(g, sample_rate, max_seconds, true);
}

void p4_granular_free(p4_granular_t *g)
{
    if (!g) return;
    if (g->buf)   { heap_caps_free(g->buf);   g->buf = NULL; }
    if (g->buf_r) { heap_caps_free(g->buf_r); g->buf_r = NULL; }
    g->buf_frames = 0;
    g->content_frames = 0;
}

void p4_granular_reset(p4_granular_t *g)
{
    if (!g) return;
    if (g->buf && g->buf_frames > 0) {
        memset(g->buf, 0, (size_t)g->buf_frames * sizeof(int16_t));
    }
    if (g->buf_r && g->buf_frames > 0) {
        memset(g->buf_r, 0, (size_t)g->buf_frames * sizeof(int16_t));
    }
    memset(g->grains, 0, sizeof(g->grains));
    memset(g->wave_peaks, 0, sizeof(g->wave_peaks));
    g->write_pos   = 0;
    g->spawn_accum = 0.0f;
    g->fb_l        = 0.0f;
    g->fb_r        = 0.0f;
}

void p4_granular_rebuild_peaks(p4_granular_t *g)
{
    if (!g || !g->buf || g->content_frames == 0) return;
    uint32_t total = g->content_frames;
    uint32_t step = total / P4_GRANULAR_VIS_BINS;
    if (step == 0) step = 1;

    for (uint32_t b = 0; b < P4_GRANULAR_VIS_BINS; b++) {
        uint32_t s0 = (b * total) / P4_GRANULAR_VIS_BINS;
        uint32_t s1 = ((b + 1u) * total) / P4_GRANULAR_VIS_BINS;
        if (s1 <= s0) s1 = s0 + 1u;
        if (s1 > total) s1 = total;
        int32_t pk = 0;
        uint32_t stride = (s1 - s0 > 64u) ? ((s1 - s0) / 64u) : 1u;
        for (uint32_t i = s0; i < s1; i += stride) {
            int32_t v = abs((int32_t)g->buf[i]);
            if (g->buf_r) {
                int32_t vr = abs((int32_t)g->buf_r[i]);
                if (vr > v) v = vr;
            }
            if (v > pk) pk = v;
        }
        uint32_t norm = (uint32_t)((pk * 127) / 32767);
        if (norm > 127u) norm = 127u;
        g->wave_peaks[b] = (uint8_t)norm;
    }
}

void p4_granular_load_pcm(p4_granular_t *g, const int16_t *pcm, uint32_t num_frames)
{
    p4_granular_load_stereo_pcm(g, pcm, pcm, num_frames);
}

void p4_granular_load_stereo_pcm(p4_granular_t *g, const int16_t *pcm_l, const int16_t *pcm_r, uint32_t num_frames)
{
    if (!g || !g->buf || !pcm_l || num_frames == 0) return;
    uint32_t n = (num_frames < g->buf_frames) ? num_frames : g->buf_frames;
    memcpy(g->buf, pcm_l, (size_t)n * sizeof(int16_t));
    if (g->buf_r) {
        memcpy(g->buf_r, pcm_r ? pcm_r : pcm_l, (size_t)n * sizeof(int16_t));
    }
    g->content_frames = n;
    g->write_pos      = n % g->buf_frames;
    g->params.freeze  = true;
    p4_granular_rebuild_peaks(g);
}

void p4_granular_load_float(p4_granular_t *g, const float *pcm_l, const float *pcm_r, uint32_t num_frames)
{
    if (!g || !g->buf || !pcm_l || num_frames == 0) return;
    uint32_t n = (num_frames < g->buf_frames) ? num_frames : g->buf_frames;
    for (uint32_t i = 0; i < n; i++) {
        float fl = clampf(pcm_l[i], -1.0f, 1.0f);
        g->buf[i] = (int16_t)(fl * 32767.0f);
        if (g->buf_r) {
            float fr = pcm_r ? clampf(pcm_r[i], -1.0f, 1.0f) : fl;
            g->buf_r[i] = (int16_t)(fr * 32767.0f);
        }
    }
    g->content_frames = n;
    g->write_pos      = n % g->buf_frames;
    g->params.freeze  = true;
    p4_granular_rebuild_peaks(g);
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
    p.window_tilt     = (p.window_tilt <= 0.01f) ? 0.5f : clampf(p.window_tilt, 0.05f, 0.95f);
    p.octave_prob     = clampf(p.octave_prob, 0.0f, 1.0f);
    p.loop_start      = clampf(p.loop_start, 0.0f, 0.95f);
    p.loop_end        = (p.loop_end <= p.loop_start + 0.01f) ? 1.0f : clampf(p.loop_end, p.loop_start + 0.02f, 1.0f);
    p.scan_speed      = clampf(p.scan_speed, -2.0f, 2.0f);
    p.overdub_mix     = clampf(p.overdub_mix, 0.0f, 0.95f);
    g->params = p;
}

static void spawn_grain_ex(p4_granular_t *g, uint8_t voice_id, float extra_pitch_ratio, float gain)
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
    uint32_t span = (g->content_frames >= 256u) ? g->content_frames : g->buf_frames;
    float r_pos = xorshift_unit(&g->rng_state);
    float r_pit = xorshift_unit(&g->rng_state) * 2.0f - 1.0f;
    float r_pan = xorshift_unit(&g->rng_state) * 2.0f - 1.0f;
    float r_rev = xorshift_unit(&g->rng_state);
    float r_oct = xorshift_unit(&g->rng_state);

    float grain_len = (p->grain_ms * 0.001f) * g->sample_rate;
    if (grain_len < 64.0f) grain_len = 64.0f;

    float jitter_st = quantize_semitones(r_pit * p->pitch_jitter, p->scale);
    float oct_st = 0.0f;
    if (r_oct < p->octave_prob) {
        oct_st = (xorshift_unit(&g->rng_state) < 0.72f) ? 12.0f : -12.0f;
    }
    float semi = p->pitch_semitones + jitter_st + oct_st;
    float rate = extra_pitch_ratio * powf(2.0f, semi * (1.0f / 12.0f));
    if (r_rev < p->reverse_prob) {
        rate = -rate;
    }

    float ls = p->loop_start;
    float le = (p->loop_end > ls + 0.01f) ? p->loop_end : 1.0f;
    float base_pos = (fabsf(p->scan_speed) > 0.005f) ? g->scan_pos : (ls + p->position * (le - ls));
    float offset_norm = base_pos + (r_pos - 0.5f) * p->spray * (le - ls);
    while (offset_norm < ls) offset_norm += (le - ls);
    while (offset_norm >= le) offset_norm -= (le - ls);
    offset_norm = clampf(offset_norm, 0.0f, 0.9995f);

    float start_pos;
    if (p->freeze) {
        start_pos = offset_norm * (float)(span - 1U);
    } else {
        float delay_frames = offset_norm * (float)(g->buf_frames - 1U);
        start_pos = (float)g->write_pos - delay_frames;
        while (start_pos < 0.0f) start_pos += (float)g->buf_frames;
        while (start_pos >= (float)g->buf_frames) start_pos -= (float)g->buf_frames;
    }

    float pan = 0.5f + 0.5f * r_pan * p->stereo_spread;
    float pan_l = p4_fast_sin_turns(0.25f * (1.0f - pan));
    float pan_r = p4_fast_sin_turns(0.25f * pan);

    p4_grain_voice_t *v = &g->grains[slot];
    v->active    = true;
    v->voice_id  = voice_id;
    v->read_pos  = start_pos;
    v->read_inc  = rate;
    v->env_phase = 0.0f;
    v->env_inc   = 1.0f / grain_len;
    v->pan_l     = pan_l;
    v->pan_r     = pan_r;
    v->gain      = gain;
    v->vis_pan   = pan;
    v->vis_pitch = clampf((jitter_st + oct_st) / 12.0f, -1.0f, 1.0f);
}

static inline void write_live_sample(p4_granular_t *g, float dl, float dr)
{
    const p4_granular_params_t *p = &g->params;
    const float inv_i16 = 1.0f / 32768.0f;
    float od = p->overdub_mix;

    if (g->buf_r) {
        float old_l = (od > 0.005f) ? ((float)g->buf[g->write_pos] * inv_i16 * od) : 0.0f;
        float old_r = (od > 0.005f) ? ((float)g->buf_r[g->write_pos] * inv_i16 * od) : 0.0f;
        float wl = p4_fast_tanhf(dl + old_l + g->fb_l * p->feedback);
        float wr = p4_fast_tanhf(dr + old_r + g->fb_r * p->feedback);
        g->buf[g->write_pos]   = (int16_t)(clampf(wl, -1.0f, 1.0f) * 32767.0f);
        g->buf_r[g->write_pos] = (int16_t)(clampf(wr, -1.0f, 1.0f) * 32767.0f);
    } else {
        float old_m = (od > 0.005f) ? ((float)g->buf[g->write_pos] * inv_i16 * od) : 0.0f;
        float mono = p4_fast_tanhf(0.5f * (dl + dr) + old_m + g->fb_l * p->feedback);
        g->buf[g->write_pos] = (int16_t)(clampf(mono, -1.0f, 1.0f) * 32767.0f);
    }
    if (++g->write_pos >= g->buf_frames) g->write_pos = 0;
    g->content_frames = g->buf_frames;
}

static inline void advance_scan(p4_granular_t *g, uint32_t frames)
{
    const p4_granular_params_t *p = &g->params;
    float ls = p->loop_start;
    float le = (p->loop_end > ls + 0.01f) ? p->loop_end : 1.0f;
    if (fabsf(p->scan_speed) > 0.005f) {
        g->scan_pos += (p->scan_speed * 0.25f) * ((float)frames / g->sample_rate);
        while (g->scan_pos >= le) g->scan_pos -= (le - ls);
        while (g->scan_pos < ls)  g->scan_pos += (le - ls);
    } else {
        g->scan_pos = ls + p->position * (le - ls);
    }
}

void p4_granular_process(p4_granular_t *g,
                         const float *in_l, const float *in_r,
                         float *out_l, float *out_r,
                         uint32_t frames)
{
    if (!g || !g->buf || g->buf_frames == 0 || !out_l || !out_r) return;

    const p4_granular_params_t *p = &g->params;
    const float spawn_step = p->density_hz / g->sample_rate;
    const uint32_t span = (g->content_frames >= 256u) ? g->content_frames : g->buf_frames;
    const float bf = (float)span;
    const float inv_i16 = 1.0f / 32768.0f;
    const float dry_g = 1.0f - p->mix;
    const float wet_g = p->mix * 0.42f;
    const float tilt = (p->window_tilt > 0.01f) ? p->window_tilt : 0.5f;

    advance_scan(g, frames);

    for (uint32_t n = 0; n < frames; n++) {
        float dl = in_l ? in_l[n] : 0.0f;
        float dr = in_r ? in_r[n] : dl;

        if (!p->freeze) {
            write_live_sample(g, dl, dr);
        }

        g->spawn_accum += spawn_step;
        if (g->spawn_accum >= 1.0f) {
            g->spawn_accum -= 1.0f;
            spawn_grain_ex(g, 0, 1.0f, 1.0f);
        }

        float acc_l = 0.0f;
        float acc_r = 0.0f;
        for (int i = 0; i < P4_GRANULAR_MAX_GRAINS; i++) {
            p4_grain_voice_t *v = &g->grains[i];
            if (!v->active) continue;

            uint32_t i0 = (uint32_t)v->read_pos;
            if (i0 >= span) i0 %= span;
            uint32_t i1 = (i0 + 1U < span) ? (i0 + 1U) : 0U;
            float frac = v->read_pos - floorf(v->read_pos);

            float sl = ((float)g->buf[i0] + frac * (float)(g->buf[i1] - g->buf[i0])) * inv_i16;
            float sr = g->buf_r
                ? (((float)g->buf_r[i0] + frac * (float)(g->buf_r[i1] - g->buf_r[i0])) * inv_i16)
                : sl;
            float win = eval_window(p->window, v->env_phase, tilt) * v->gain;

            acc_l += sl * win * v->pan_l;
            acc_r += sr * win * v->pan_r;

            v->read_pos += v->read_inc;
            if (v->read_pos < 0.0f) v->read_pos += bf;
            else if (v->read_pos >= bf) v->read_pos -= bf;

            v->env_phase += v->env_inc;
            if (v->env_phase >= 1.0f) {
                v->active = false;
            }
        }

        g->fb_l = acc_l * 0.42f;
        g->fb_r = acc_r * 0.42f;
        out_l[n] = dl * dry_g + acc_l * wet_g;
        out_r[n] = dr * dry_g + acc_r * wet_g;
    }
}

void p4_granular_get_vis(const p4_granular_t *g, p4_granular_vis_t *out)
{
    if (!g || !out) return;
    uint32_t span = (g->content_frames >= 256u) ? g->content_frames : g->buf_frames;
    float inv_span = (span > 0) ? (1.0f / (float)span) : 0.0f;

    out->playhead_norm = g->scan_pos;
    out->loop_start    = g->params.loop_start;
    out->loop_end      = (g->params.loop_end > g->params.loop_start + 0.01f) ? g->params.loop_end : 1.0f;
    memcpy(out->wave_peaks, g->wave_peaks, P4_GRANULAR_VIS_BINS);

    uint8_t cnt = 0;
    for (int i = 0; i < P4_GRANULAR_MAX_GRAINS; i++) {
        const p4_grain_voice_t *v = &g->grains[i];
        if (!v->active) continue;
        p4_grain_vis_item_t *it = &out->grains[cnt++];
        it->pos_norm   = clampf(v->read_pos * inv_span, 0.0f, 1.0f);
        it->age_norm   = clampf(v->env_phase, 0.0f, 1.0f);
        it->pan        = v->vis_pan;
        it->pitch_norm = v->vis_pitch;
        it->reverse    = (v->read_inc < 0.0f);
    }
    out->active_count = cnt;
}

/* ============================================================================
 * Polyphonic 6-Voice Granular Synthesizer Wrapper
 * ============================================================================ */
void p4_granular_poly_init(p4_granular_poly_t *poly, p4_granular_t *shared_engine)
{
    if (!poly) return;
    memset(poly, 0, sizeof(*poly));
    poly->engine      = shared_engine;
    poly->attack_s    = 0.06f;
    poly->decay_s     = 0.35f;
    poly->sustain_lvl = 0.80f;
    poly->release_s   = 0.65f;
}

void p4_granular_poly_set_adsr(p4_granular_poly_t *poly, float attack_s, float decay_s,
                               float sustain_lvl, float release_s)
{
    if (!poly) return;
    poly->attack_s    = clampf(attack_s,    0.004f, 4.0f);
    poly->decay_s     = clampf(decay_s,     0.010f, 4.0f);
    poly->sustain_lvl = clampf(sustain_lvl, 0.0f,   1.0f);
    poly->release_s   = clampf(release_s,   0.015f, 6.0f);
}

void p4_granular_poly_set_hold(p4_granular_poly_t *poly, bool hold)
{
    if (!poly) return;
    poly->drone_hold = hold;
}

void p4_granular_poly_note_on(p4_granular_poly_t *poly, uint8_t note, float velocity)
{
    if (!poly || !poly->engine) return;
    int slot = -1;
    uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < P4_GRANULAR_POLY_VOICES; i++) {
        if (poly->voices[i].active && poly->voices[i].note == note) {
            slot = i;
            break;
        }
        if (!poly->voices[i].active && slot < 0) {
            slot = i;
        }
    }
    if (slot < 0) {
        for (int i = 0; i < P4_GRANULAR_POLY_VOICES; i++) {
            if (poly->voices[i].age_ticks < oldest) {
                oldest = poly->voices[i].age_ticks;
                slot = i;
            }
        }
    }
    if (slot < 0) slot = 0;

    p4_gran_poly_voice_t *v = &poly->voices[slot];
    v->active      = true;
    v->gate        = true;
    v->note        = note;
    v->velocity    = clampf(velocity, 0.1f, 1.0f);
    v->pitch_ratio = powf(2.0f, ((float)note - 60.0f) * (1.0f / 12.0f));
    v->env_stage   = 1;
    v->spawn_accum = 1.0f; /* Immediate grain on key strike */
    v->age_ticks   = ++poly->tick_counter;
}

void p4_granular_poly_note_off(p4_granular_poly_t *poly, uint8_t note)
{
    if (!poly) return;
    for (int i = 0; i < P4_GRANULAR_POLY_VOICES; i++) {
        if (poly->voices[i].active && poly->voices[i].note == note) {
            poly->voices[i].gate = false;
            poly->voices[i].env_stage = 4;
        }
    }
}

void p4_granular_poly_all_notes_off(p4_granular_poly_t *poly)
{
    if (!poly) return;
    for (int i = 0; i < P4_GRANULAR_POLY_VOICES; i++) {
        poly->voices[i].active = false;
        poly->voices[i].gate   = false;
        poly->voices[i].env    = 0.0f;
    }
    if (poly->engine) {
        memset(poly->engine->grains, 0, sizeof(poly->engine->grains));
    }
}

void p4_granular_poly_process(p4_granular_poly_t *poly,
                              const float *live_in_l, const float *live_in_r,
                              float *out_l, float *out_r,
                              uint32_t frames)
{
    if (!poly || !poly->engine || !poly->engine->buf || !out_l || !out_r) return;
    p4_granular_t *g = poly->engine;
    const p4_granular_params_t *p = &g->params;
    const uint32_t span = (g->content_frames >= 256u) ? g->content_frames : g->buf_frames;
    const float bf = (float)span;
    const float inv_i16 = 1.0f / 32768.0f;
    const float tilt = (p->window_tilt > 0.01f) ? p->window_tilt : 0.5f;

    /* Count active poly voices to scale per-voice density fairly */
    int n_active = 0;
    for (int v = 0; v < P4_GRANULAR_POLY_VOICES; v++) {
        if (poly->voices[v].active) n_active++;
    }

    float atk_inc = 1.0f / (poly->attack_s  * g->sample_rate);
    float dec_inc = 1.0f / (poly->decay_s   * g->sample_rate);
    float rel_inc = 1.0f / (poly->release_s * g->sample_rate);
    float per_voice_density = p->density_hz / (float)(n_active > 1 ? n_active : 1);
    float spawn_step = per_voice_density / g->sample_rate;

    advance_scan(g, frames);

    for (uint32_t n = 0; n < frames; n++) {
        float dl = live_in_l ? live_in_l[n] : 0.0f;
        float dr = live_in_r ? live_in_r[n] : dl;

        if (!p->freeze) {
            write_live_sample(g, dl, dr);
        }

        /* Advance ADSR & spawn grains per active poly voice */
        bool any_voice = false;
        for (int vi = 0; vi < P4_GRANULAR_POLY_VOICES; vi++) {
            p4_gran_poly_voice_t *pv = &poly->voices[vi];
            if (!pv->active) continue;
            any_voice = true;

            if (pv->env_stage == 1) {
                pv->env += atk_inc;
                if (pv->env >= 1.0f) { pv->env = 1.0f; pv->env_stage = 2; }
            } else if (pv->env_stage == 2) {
                pv->env -= dec_inc * (1.0f - poly->sustain_lvl);
                if (pv->env <= poly->sustain_lvl) { pv->env = poly->sustain_lvl; pv->env_stage = 3; }
            } else if (pv->env_stage == 4) {
                pv->env -= rel_inc;
                if (pv->env <= 0.001f) { pv->env = 0.0f; pv->active = false; continue; }
            }

            pv->spawn_accum += spawn_step;
            if (pv->spawn_accum >= 1.0f) {
                pv->spawn_accum -= 1.0f;
                spawn_grain_ex(g, (uint8_t)vi, pv->pitch_ratio, pv->velocity * pv->env);
            }
        }

        /* Drone Hold mode when no MIDI keys are held */
        if (poly->drone_hold && !any_voice) {
            g->spawn_accum += p->density_hz / g->sample_rate;
            if (g->spawn_accum >= 1.0f) {
                g->spawn_accum -= 1.0f;
                spawn_grain_ex(g, 0, 1.0f, 0.85f);
            }
        }

        /* Render all active grains */
        float acc_l = 0.0f, acc_r = 0.0f;
        for (int i = 0; i < P4_GRANULAR_MAX_GRAINS; i++) {
            p4_grain_voice_t *gr = &g->grains[i];
            if (!gr->active) continue;

            uint32_t i0 = (uint32_t)gr->read_pos;
            if (i0 >= span) i0 %= span;
            uint32_t i1 = (i0 + 1U < span) ? (i0 + 1U) : 0U;
            float frac = gr->read_pos - floorf(gr->read_pos);

            float sl = ((float)g->buf[i0] + frac * (float)(g->buf[i1] - g->buf[i0])) * inv_i16;
            float sr = g->buf_r
                ? (((float)g->buf_r[i0] + frac * (float)(g->buf_r[i1] - g->buf_r[i0])) * inv_i16)
                : sl;
            float win = eval_window(p->window, gr->env_phase, tilt) * gr->gain;

            acc_l += sl * win * gr->pan_l;
            acc_r += sr * win * gr->pan_r;

            gr->read_pos += gr->read_inc;
            if (gr->read_pos < 0.0f) gr->read_pos += bf;
            else if (gr->read_pos >= bf) gr->read_pos -= bf;

            gr->env_phase += gr->env_inc;
            if (gr->env_phase >= 1.0f) {
                gr->active = false;
            }
        }

        g->fb_l = acc_l * 0.42f;
        g->fb_r = acc_r * 0.42f;
        out_l[n] = acc_l * 0.48f;
        out_r[n] = acc_r * 0.48f;
    }
}
