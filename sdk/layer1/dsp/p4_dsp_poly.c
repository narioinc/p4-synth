#include "p4synth/p4_dsp.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_controls.h"

#include <math.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_dsp.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

#define DELAY_MAX_SAMPLES 36000 /* 0.75s @ 48 kHz (stored in 32MB PSRAM) */

typedef enum {
    ENV_IDLE = 0,
    ENV_ATTACK,
    ENV_DECAY,
    ENV_SUSTAIN,
    ENV_RELEASE,
} env_stage_t;

typedef struct {
    bool active;
    uint8_t note;
    float velocity;
    float phase;
    float sub_phase;
    float phase_inc;
    float env;
    env_stage_t stage;
    float pan_l;
    float pan_r;
} poly_voice_t;

struct p4_poly_synth {
    float sample_rate;
    float inv_sr;
    uint8_t waveform;       /* 0=Saw, 1=Square, 2=Tri, 3=Sine */
    float sub_mix;
    float detune;
    float cutoff_norm;
    float resonance_q;
    float attack_s;
    float decay_s;
    float sustain;
    float release_s;
    float lfo_rate_hz;
    float lfo_depth;
    float lfo_phase;
    float delay_time_s;
    float delay_fb;
    float delay_mix;
    float pitch_bend;
    float biquad_coeffs[5];
    float biquad_w_l[2];
    float biquad_w_r[2];
    float dc_x_l, dc_y_l;
    float dc_x_r, dc_y_r;
    float *delay_l;
    float *delay_r;
    size_t delay_pos;
    poly_voice_t voices[P4_POLY_MAX_VOICES];
};

static DRAM_ATTR __attribute__((aligned(16))) p4_poly_synth_t s_default_synth;
static DRAM_ATTR __attribute__((aligned(16))) float s_voice_buf[P4_AUDIO_MAX_BLOCK_FRAMES];
static DRAM_ATTR __attribute__((aligned(16))) float s_tmp_buf[P4_AUDIO_MAX_BLOCK_FRAMES];

static inline float flush_denormal(float x)
{
    return (fabsf(x) < 1e-18f || !isfinite(x)) ? 0.0f : x;
}

static inline float poly_blep(float t, float dt)
{
    if (dt <= 0.0f) return 0.0f;
    if (t < dt) {
        t /= dt;
        return t + t - t * t - 1.0f;
    } else if (t > 1.0f - dt) {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static void update_filter(p4_poly_synth_t *s, float mod_offset)
{
    float f = s->cutoff_norm + mod_offset;
    if (f < 0.002f) f = 0.002f;
    if (f > 0.42f) f = 0.42f;
    dsps_biquad_gen_lpf_f32(s->biquad_coeffs, f, s->resonance_q);
}

static float midi_note_to_freq(uint8_t note, float bend_semi)
{
    float n = (float)note + bend_semi;
    return 440.0f * powf(2.0f, (n - 69.0f) / 12.0f);
}

p4_poly_synth_t *p4_poly_synth_default(void)
{
    return &s_default_synth;
}

void p4_poly_synth_init(p4_poly_synth_t *s, uint32_t sample_rate)
{
    float *dl = s->delay_l;
    float *dr = s->delay_r;
    memset(s, 0, sizeof(*s));
    s->delay_l = dl;
    s->delay_r = dr;

    if (!s->delay_l) {
        s->delay_l = (float *)heap_caps_calloc(DELAY_MAX_SAMPLES, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s->delay_r) {
        s->delay_r = (float *)heap_caps_calloc(DELAY_MAX_SAMPLES, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    s->sample_rate  = (float)sample_rate;
    s->inv_sr       = 1.0f / s->sample_rate;
    s->waveform     = 0;
    s->sub_mix      = 0.25f;
    s->detune       = 0.003f;
    s->cutoff_norm  = 0.12f;
    s->resonance_q  = 1.3f;
    s->attack_s     = 0.008f;
    s->decay_s      = 0.20f;
    s->sustain      = 0.65f;
    s->release_s    = 0.30f;
    s->lfo_rate_hz  = 4.0f;
    s->lfo_depth    = 0.0f;
    s->delay_time_s = 0.28f;
    s->delay_fb     = 0.35f;
    s->delay_mix    = 0.22f;
    update_filter(s, 0.0f);
}

void p4_poly_synth_register_controls(void)
{
    const p4_ctrl_desc_t defs[] = {
        { .id = P4_POLY_CTRL_WAVEFORM,   .type = P4_CTRL_POT,   .group = "Osc",    .label = "Wave",      .min = 0, .max = 1, .def = 0.00f, .midi_cc = 70, .midi_note = -1 },
        { .id = P4_POLY_CTRL_SUB_MIX,    .type = P4_CTRL_POT,   .group = "Osc",    .label = "Sub Osc",   .min = 0, .max = 1, .def = 0.25f, .midi_cc = 75, .midi_note = -1 },
        { .id = P4_POLY_CTRL_DETUNE,     .type = P4_CTRL_POT,   .group = "Osc",    .label = "Detune",    .min = 0, .max = 1, .def = 0.15f, .midi_cc = 76, .midi_note = -1 },
        { .id = P4_POLY_CTRL_CUTOFF,     .type = P4_CTRL_FADER, .group = "Filter", .label = "Cutoff",    .min = 0, .max = 1, .def = 0.55f, .midi_cc = 74, .midi_note = -1 },
        { .id = P4_POLY_CTRL_RESONANCE,  .type = P4_CTRL_FADER, .group = "Filter", .label = "Resonance", .min = 0, .max = 1, .def = 0.18f, .midi_cc = 71, .midi_note = -1 },
        { .id = P4_POLY_CTRL_ATTACK,     .type = P4_CTRL_FADER, .group = "Env",    .label = "Attack",    .min = 0, .max = 1, .def = 0.05f, .midi_cc = 73, .midi_note = -1 },
        { .id = P4_POLY_CTRL_DECAY,      .type = P4_CTRL_FADER, .group = "Env",    .label = "Decay",     .min = 0, .max = 1, .def = 0.25f, .midi_cc = 77, .midi_note = -1 },
        { .id = P4_POLY_CTRL_SUSTAIN,    .type = P4_CTRL_FADER, .group = "Env",    .label = "Sustain",   .min = 0, .max = 1, .def = 0.65f, .midi_cc = 78, .midi_note = -1 },
        { .id = P4_POLY_CTRL_RELEASE,    .type = P4_CTRL_FADER, .group = "Env",    .label = "Release",   .min = 0, .max = 1, .def = 0.30f, .midi_cc = 72, .midi_note = -1 },
        { .id = P4_POLY_CTRL_LFO_RATE,   .type = P4_CTRL_POT,   .group = "Mod",    .label = "LFO Rate",  .min = 0, .max = 1, .def = 0.30f, .midi_cc = 79, .midi_note = -1 },
        { .id = P4_POLY_CTRL_LFO_DEPTH,  .type = P4_CTRL_POT,   .group = "Mod",    .label = "LFO Depth", .min = 0, .max = 1, .def = 0.00f, .midi_cc =  1, .midi_note = -1 },
        { .id = P4_POLY_CTRL_DELAY_TIME, .type = P4_CTRL_POT,   .group = "FX",     .label = "Delay Tm",  .min = 0, .max = 1, .def = 0.38f, .midi_cc = 91, .midi_note = -1 },
        { .id = P4_POLY_CTRL_DELAY_FB,   .type = P4_CTRL_POT,   .group = "FX",     .label = "Feedback",  .min = 0, .max = 1, .def = 0.35f, .midi_cc = 92, .midi_note = -1 },
        { .id = P4_POLY_CTRL_DELAY_MIX,  .type = P4_CTRL_FADER, .group = "FX",     .label = "Delay Mix", .min = 0, .max = 1, .def = 0.22f, .midi_cc = 93, .midi_note = -1 },
        { .id = P4_POLY_CTRL_VOLUME,     .type = P4_CTRL_FADER, .group = "Master", .label = "Volume",    .min = 0, .max = 1, .def = 0.95f, .midi_cc =  7, .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(defs) / sizeof(defs[0]); i++) {
        p4_ctrl_register(&defs[i]);
    }
}

static void apply_param(p4_poly_synth_t *s, uint16_t id, float v)
{
    switch (id) {
        case P4_POLY_CTRL_WAVEFORM:   s->waveform = (uint8_t)(v * 3.99f); break;
        case P4_POLY_CTRL_SUB_MIX:    s->sub_mix = v; break;
        case P4_POLY_CTRL_DETUNE:     s->detune = v * 0.02f; break;
        case P4_POLY_CTRL_CUTOFF:     s->cutoff_norm = 0.004f + (v * v) * 0.36f; update_filter(s, 0.0f); break;
        case P4_POLY_CTRL_RESONANCE:  s->resonance_q = 0.707f + v * 3.8f; update_filter(s, 0.0f); break;
        case P4_POLY_CTRL_ATTACK:     s->attack_s = 0.002f + v * v * 1.2f; break;
        case P4_POLY_CTRL_DECAY:      s->decay_s = 0.02f + v * v * 1.5f; break;
        case P4_POLY_CTRL_SUSTAIN:    s->sustain = v; break;
        case P4_POLY_CTRL_RELEASE:    s->release_s = 0.02f + v * v * 2.0f; break;
        case P4_POLY_CTRL_LFO_RATE:   s->lfo_rate_hz = 0.3f + v * 14.0f; break;
        case P4_POLY_CTRL_LFO_DEPTH:  s->lfo_depth = v; break;
        case P4_POLY_CTRL_DELAY_TIME: s->delay_time_s = 0.05f + v * 0.65f; break;
        case P4_POLY_CTRL_DELAY_FB:   s->delay_fb = v * 0.80f; break;
        case P4_POLY_CTRL_DELAY_MIX:  s->delay_mix = v * 0.75f; break;
        default: break;
    }
}

static void note_on(p4_poly_synth_t *s, uint8_t note, float velocity)
{
    int slot = -1;
    for (int i = 0; i < P4_POLY_MAX_VOICES; i++) {
        if (!s->voices[i].active) { slot = i; break; }
    }
    if (slot < 0) {
        slot = 0;
        for (int i = 1; i < P4_POLY_MAX_VOICES; i++) {
            if (s->voices[i].env < s->voices[slot].env) slot = i;
        }
    }

    poly_voice_t *v = &s->voices[slot];
    v->active = true;
    v->note = note;
    v->velocity = velocity > 0.05f ? velocity : 0.5f;
    v->phase = 0.0f;
    v->sub_phase = 0.0f;
    v->phase_inc = midi_note_to_freq(note, s->pitch_bend) * s->inv_sr;
    if (v->phase_inc > 0.45f) v->phase_inc = 0.45f;
    v->stage = ENV_ATTACK;
    float pan = 0.5f + ((float)((int)note - 60) * 0.012f);
    if (pan < 0.2f) pan = 0.2f;
    if (pan > 0.8f) pan = 0.8f;
    v->pan_l = cosf(pan * (float)(M_PI * 0.5));
    v->pan_r = sinf(pan * (float)(M_PI * 0.5));
}

static void note_off(p4_poly_synth_t *s, uint8_t note)
{
    for (int i = 0; i < P4_POLY_MAX_VOICES; i++) {
        if (s->voices[i].active && s->voices[i].note == note && s->voices[i].stage != ENV_RELEASE) {
            s->voices[i].stage = ENV_RELEASE;
        }
    }
}

void IRAM_ATTR p4_poly_synth_render(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx)
{
    p4_poly_synth_t *s = (p4_poly_synth_t *)user_ctx;
    if (!s) return;

    for (size_t e = 0; e < num_events; e++) {
        const p4_event_t *ev = &events[e];
        switch (ev->type) {
            case P4_EVT_NOTE_ON:
                if (ev->value > 0.0f) note_on(s, (uint8_t)ev->id, ev->value);
                else note_off(s, (uint8_t)ev->id);
                break;
            case P4_EVT_NOTE_OFF:
                note_off(s, (uint8_t)ev->id);
                break;
            case P4_EVT_PITCH_BEND:
                s->pitch_bend = ev->value * 2.0f;
                for (int i = 0; i < P4_POLY_MAX_VOICES; i++) {
                    if (s->voices[i].active) {
                        s->voices[i].phase_inc = midi_note_to_freq(s->voices[i].note, s->pitch_bend) * s->inv_sr;
                    }
                }
                break;
            case P4_EVT_CTRL_VALUE:
                apply_param(s, ev->id, ev->value);
                break;
            case P4_EVT_CC:
                if (ev->id == 74) apply_param(s, P4_POLY_CTRL_CUTOFF, ev->value);
                else if (ev->id == 71) apply_param(s, P4_POLY_CTRL_RESONANCE, ev->value);
                else if (ev->id == 1)  apply_param(s, P4_POLY_CTRL_LFO_DEPTH, ev->value);
                break;
            default:
                break;
        }
    }

    /* Block-rate LFO modulating filter cutoff */
    s->lfo_phase += (s->lfo_rate_hz * (float)num_frames) * s->inv_sr;
    if (s->lfo_phase >= 1.0f) s->lfo_phase -= 1.0f;
    if (s->lfo_depth > 0.005f) {
        float lfo = sinf(s->lfo_phase * 2.0f * (float)M_PI);
        update_filter(s, lfo * s->lfo_depth * 0.08f);
    }

    const float atk_step = 1.0f / (s->attack_s * s->sample_rate);
    const float dec_step = 1.0f / (s->decay_s * s->sample_rate);
    const float rel_step = 1.0f / (s->release_s * s->sample_rate);
    const float sustain = s->sustain;
    const float voice_gain = 0.36f;
    const uint8_t wf = s->waveform;
    const float sub_mix = s->sub_mix;
    const float sub_ratio = 0.5f * (1.0f + s->detune);

    for (int i = 0; i < P4_POLY_MAX_VOICES; i++) {
        poly_voice_t *v = &s->voices[i];
        if (!v->active) continue;

        float phase = v->phase;
        float sp = v->sub_phase;
        const float inc = v->phase_inc;
        const float sinc = inc * sub_ratio;
        float env = v->env;
        env_stage_t stage = v->stage;
        const float gain = v->velocity * voice_gain;

        for (size_t n = 0; n < num_frames; n++) {
            float osc = 0.0f;
            if (wf == 0) {
                osc = (2.0f * phase - 1.0f) - poly_blep(phase, inc);
            } else if (wf == 1) {
                float sq = phase < 0.5f ? 1.0f : -1.0f;
                sq += poly_blep(phase, inc);
                float p2 = phase + 0.5f; if (p2 >= 1.0f) p2 -= 1.0f;
                sq -= poly_blep(p2, inc);
                osc = sq;
            } else if (wf == 2) {
                osc = 1.0f - 4.0f * fabsf(phase - 0.5f);
            } else {
                osc = sinf(phase * 2.0f * (float)M_PI);
            }

            if (sub_mix > 0.01f) {
                float sub = sp < 0.5f ? 1.0f : -1.0f;
                osc = osc * (1.0f - sub_mix * 0.5f) + sub * (sub_mix * 0.5f);
            }

            phase += inc; if (phase >= 1.0f) phase -= 1.0f;
            sp += sinc;   if (sp >= 1.0f) sp -= 1.0f;

            switch (stage) {
                case ENV_ATTACK:
                    env += atk_step;
                    if (env >= 1.0f) { env = 1.0f; stage = ENV_DECAY; }
                    break;
                case ENV_DECAY:
                    env -= dec_step;
                    if (env <= sustain) { env = sustain; stage = ENV_SUSTAIN; }
                    break;
                case ENV_SUSTAIN:
                    break;
                case ENV_RELEASE:
                    env -= rel_step;
                    if (env <= 0.0001f) { env = 0.0f; stage = ENV_IDLE; v->active = false; }
                    break;
                default:
                    env = 0.0f;
                    break;
            }
            s_voice_buf[n] = osc * env * gain;
        }

        v->phase = phase;
        v->sub_phase = sp;
        v->env = env;
        v->stage = stage;

        dsps_mulc_f32(s_voice_buf, s_tmp_buf, (int)num_frames, v->pan_l, 1, 1);
        dsps_add_f32(left, s_tmp_buf, left, (int)num_frames, 1, 1, 1);

        dsps_mulc_f32(s_voice_buf, s_tmp_buf, (int)num_frames, v->pan_r, 1, 1);
        dsps_add_f32(right, s_tmp_buf, right, (int)num_frames, 1, 1, 1);
    }

    /* Master stereo resonant low-pass filter using ESP-DSP PIE SIMD biquad */
    dsps_biquad_f32(left, left, (int)num_frames, s->biquad_coeffs, s->biquad_w_l);
    dsps_biquad_f32(right, right, (int)num_frames, s->biquad_coeffs, s->biquad_w_r);
    s->biquad_w_l[0] = flush_denormal(s->biquad_w_l[0]);
    s->biquad_w_l[1] = flush_denormal(s->biquad_w_l[1]);
    s->biquad_w_r[0] = flush_denormal(s->biquad_w_r[0]);
    s->biquad_w_r[1] = flush_denormal(s->biquad_w_r[1]);

    /* Stereo Ping-Pong Delay (PSRAM-backed, soft-clipped feedback loop prevents runaway) */
    if (s->delay_l && s->delay_r && s->delay_mix > 0.01f) {
        size_t d_len = (size_t)(s->delay_time_s * s->sample_rate);
        if (d_len < 64) d_len = 64;
        if (d_len >= DELAY_MAX_SAMPLES) d_len = DELAY_MAX_SAMPLES - 1;
        size_t pos = s->delay_pos;
        const float fb = s->delay_fb;
        const float mix = s->delay_mix;

        for (size_t n = 0; n < num_frames; n++) {
            size_t rpos = (pos + DELAY_MAX_SAMPLES - d_len) % DELAY_MAX_SAMPLES;
            float dl = flush_denormal(s->delay_l[rpos]);
            float dr = flush_denormal(s->delay_r[rpos]);
            s->delay_l[pos] = tanhf(left[n] + dr * fb);
            s->delay_r[pos] = tanhf(right[n] + dl * fb);
            left[n]  += dl * mix;
            right[n] += dr * mix;
            pos++;
            if (pos >= DELAY_MAX_SAMPLES) pos = 0;
        }
        s->delay_pos = pos;
    }

    /* DC blocker + warm soft-clipper */
    float dxl = s->dc_x_l, dyl = s->dc_y_l;
    float dxr = s->dc_x_r, dyr = s->dc_y_r;
    for (size_t n = 0; n < num_frames; n++) {
        float xl = flush_denormal(left[n]);
        float yl = xl - dxl + 0.995f * dyl;
        dxl = xl; dyl = flush_denormal(yl);
        left[n] = tanhf(dyl);

        float xr = flush_denormal(right[n]);
        float yr = xr - dxr + 0.995f * dyr;
        dxr = xr; dyr = flush_denormal(yr);
        right[n] = tanhf(dyr);
    }
    s->dc_x_l = dxl; s->dc_y_l = dyl;
    s->dc_x_r = dxr; s->dc_y_r = dyr;
}
