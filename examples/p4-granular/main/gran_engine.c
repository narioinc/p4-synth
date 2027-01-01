#include "gran_engine.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_fastmath.h"

static const char *TAG = "gran_engine";

#define GRAN_MAX_SEC     8.0f
#define GRAN_SYNTH_LEN   (48000u * 4u)
#define FX_CHOR_LEN      2048u
#define FX_DLY_LEN       48000u
#define FX_SHIM_LEN      4096u
#define FX_REV_COMBS     4
#define FX_REV_APS       2

static const uint16_t s_clens_l[FX_REV_COMBS] = { 1687, 1601, 2053, 2251 };
static const uint16_t s_clens_r[FX_REV_COMBS] = { 1709, 1627, 2081, 2273 };
static const uint16_t s_alens_l[FX_REV_APS]   = { 347, 113 };
static const uint16_t s_alens_r[FX_REV_APS]   = { 359, 127 };

static const char *s_builtin_names[GRAN_NUM_BUILTIN_SRCS] = {
    "CELESTIAL PAD", "GLASS BELLS",  "TAPE STRINGS", "ANALOG BRASS",
    "VOCAL CHOIR",   "CRYSTAL HARP", "CINEMA DRONE", "WARM RHODES"
};

typedef struct { float *buf; uint16_t len, idx; float lp; } gcomb_t;
typedef struct { float *buf; uint16_t len, idx; } gap_t;

static p4_granular_t      s_gran;
static p4_granular_poly_t s_poly;
static float              s_sr = 48000.0f, s_inv_sr = 1.0f / 48000.0f;

/* SD WAV catalog */
static p4_wav_sample_t s_sd_wavs[GRAN_MAX_SD_WAVS];
static uint8_t         s_num_sd_wavs = 0;

/* State snapshot backing */
static gran_snapshot_t s_st;
static float s_loop_start = 0.0f, s_loop_end = 1.0f;

/* Sub-oscillator + LFOs + SVF */
static float    s_sub_ph = 0.0f, s_sub_freq = 130.81f, s_sub_env = 0.0f;
static float    s_lfo1_ph = 0.0f, s_lfo2_ph = 0.0f;
static float    s_lfo1_sh = 0.0f, s_lfo2_sh = 0.0f;
static uint32_t s_rng = 0xCAFEBABEu;
static float    s_svf_lp_l = 0, s_svf_bp_l = 0, s_svf_lp_r = 0, s_svf_bp_r = 0;

/* FX buffers */
static float    s_chor_l[FX_CHOR_LEN], s_chor_r[FX_CHOR_LEN];
static uint32_t s_chor_idx = 0;
static float    s_chor_ph1 = 0, s_chor_ph2 = 0.37f;
static float   *s_dly_l = NULL, *s_dly_r = NULL;
static uint32_t s_dly_idx = 0;
static float    s_dly_lp_l = 0, s_dly_lp_r = 0;
static gcomb_t  s_comb_l[FX_REV_COMBS], s_comb_r[FX_REV_COMBS];
static gap_t    s_ap_l[FX_REV_APS],     s_ap_r[FX_REV_APS];
static float   *s_shim_buf = NULL;
static uint32_t s_shim_w = 0;
static float    s_shim_r1 = 0.0f, s_shim_r2 = (float)(FX_SHIM_LEN / 2);

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float flush_dn(float x)
{
    return (fabsf(x) < 1e-20f) ? 0.0f : x;
}

static inline float rand_bipolar(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return ((float)(s_rng >> 8) * (1.0f / 8388608.0f)) - 1.0f;
}

static float eval_lfo(gran_lfo_wave_t w, float *ph, float *sh, float rate_hz, float dt)
{
    *ph += rate_hz * dt;
    if (*ph >= 1.0f) {
        *ph -= 1.0f;
        *sh = rand_bipolar();
    }
    switch (w) {
    case GRAN_LFO_TRI: return (*ph < 0.5f) ? (*ph * 4.0f - 1.0f) : (3.0f - *ph * 4.0f);
    case GRAN_LFO_SAW: return *ph * 2.0f - 1.0f;
    case GRAN_LFO_SH:  return *sh;
    case GRAN_LFO_SIN:
    default:           return p4_fast_sin_turns(*ph);
    }
}

void gran_engine_toast(const char *msg)
{
    if (!msg) return;
    snprintf(s_st.toast, sizeof(s_st.toast), "%s", msg);
    s_st.toast_ticks = 45;
}

static void sync_granular_params(float m_pos, float m_size, float m_dens,
                                 float m_spray, float m_pitch, float m_rev)
{
    p4_granular_params_t p = s_gran.params;
    p.position        = clampf(s_st.pos + m_pos, 0.0f, 1.0f);
    p.grain_ms        = 14.0f + clampf(s_st.size + m_size, 0.0f, 1.0f) * 340.0f;
    p.density_hz      = 2.0f + clampf(s_st.density + m_dens, 0.0f, 1.0f) * 58.0f;
    p.pitch_semitones = (clampf(s_st.pitch + m_pitch, 0.0f, 1.0f) - 0.5f) * 48.0f;
    p.pitch_jitter    = s_st.pitch_jit * 12.0f;
    p.spray           = clampf(s_st.spray + m_spray, 0.0f, 1.0f);
    p.stereo_spread   = s_st.spread;
    p.reverse_prob    = clampf(s_st.rev_prob + m_rev, 0.0f, 1.0f);
    p.octave_prob     = s_st.oct_prob;
    p.window          = s_st.window;
    p.window_tilt     = 0.05f + s_st.tilt * 0.90f;
    p.scale           = s_st.scale;
    p.freeze          = s_st.freeze;
    p.loop_start      = s_loop_start;
    p.loop_end        = s_loop_end;
    p.scan_speed      = (s_st.scan - 0.5f) * 4.0f;
    p.mix             = 1.0f;
    p4_granular_set_params(&s_gran, &p);

    float atk = 0.008f + s_st.attack  * s_st.attack  * 2.2f;
    float dec = 0.040f + s_st.decay   * s_st.decay   * 2.5f;
    float rel = 0.050f + s_st.release * s_st.release * 3.5f;
    p4_granular_poly_set_adsr(&s_poly, atk, dec, s_st.sustain, rel);
    p4_granular_poly_set_hold(&s_poly, s_st.hold);
}

static void synthesize_builtin_source(uint8_t idx)
{
    if (idx >= GRAN_NUM_BUILTIN_SRCS) idx = 0;
    float *tl = (float *)heap_caps_malloc(GRAN_SYNTH_LEN * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    float *tr = (float *)heap_caps_malloc(GRAN_SYNTH_LEN * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tl || !tr) {
        if (tl) heap_caps_free(tl);
        if (tr) heap_caps_free(tr);
        return;
    }

    static const float chord_c9[6]  = { 130.81f, 196.00f, 246.94f, 293.66f, 329.63f, 392.00f };
    static const float bell_f[5]    = { 261.63f, 392.00f, 523.25f, 659.25f, 783.99f };
    static const float harp_f[8]    = { 130.81f, 196.00f, 261.63f, 293.66f, 329.63f, 392.00f, 493.88f, 587.33f };

    for (uint32_t i = 0; i < GRAN_SYNTH_LEN; i++) {
        float t = (float)i * s_inv_sr;
        float env_fade = 1.0f;
        if (i < 960u) env_fade = (float)i / 960.0f;
        else if (i > GRAN_SYNTH_LEN - 960u) env_fade = (float)(GRAN_SYNTH_LEN - i) / 960.0f;

        float sl = 0.0f, sr = 0.0f;
        switch (idx) {
        case 0: { /* CELESTIAL PAD */
            float m = 0.5f + 0.5f * sinf(6.283185f * 0.25f * t);
            for (int h = 0; h < 6; h++) {
                float fl = chord_c9[h] * (1.0f + 0.0025f * sinf(6.283185f * (0.25f + 0.09f * h) * t));
                float fr = chord_c9[h] * (1.0f - 0.0025f * sinf(6.283185f * (0.28f + 0.07f * h) * t));
                float w = (h < 3) ? (1.0f - 0.3f * m) : (0.35f + 0.65f * m);
                sl += w * sinf(6.283185f * fl * t);
                sr += w * sinf(6.283185f * fr * t);
            }
            sl = tanhf(sl * 0.32f); sr = tanhf(sr * 0.32f);
            break;
        }
        case 1: { /* GLASS BELLS (FM chimes) */
            for (int b = 0; b < 5; b++) {
                float tb = t - (float)b * 0.72f;
                if (tb < 0.0f) continue;
                float e = expf(-tb * 1.4f);
                float mod = sinf(6.283185f * bell_f[b] * 2.756f * tb) * (2.6f * e);
                float v = sinf(6.283185f * bell_f[b] * tb + mod) * e * 0.45f;
                float pan = 0.2f + 0.15f * (float)b;
                sl += v * (1.0f - pan); sr += v * pan;
            }
            break;
        }
        case 2: { /* TAPE STRINGS */
            for (int h = 0; h < 6; h++) {
                float f = chord_c9[h] * (1.0f + 0.004f * sinf(6.283185f * 1.2f * t + (float)h));
                float p1 = fmodf(f * t, 1.0f) * 2.0f - 1.0f;
                float p2 = fmodf(f * 1.006f * t, 1.0f) * 2.0f - 1.0f;
                sl += (p1 * 0.16f + sinf(6.283185f * f * t) * 0.18f);
                sr += (p2 * 0.16f + sinf(6.283185f * f * 1.003f * t) * 0.18f);
            }
            sl = tanhf(sl * 0.45f); sr = tanhf(sr * 0.45f);
            break;
        }
        case 3: { /* ANALOG BRASS */
            float sw = 0.3f + 0.7f * sinf(3.14159f * t * 0.25f);
            for (int h = 0; h < 4; h++) {
                float f = chord_c9[h] * 0.5f;
                float s1 = 0.0f, s2 = 0.0f;
                for (int k = 1; k <= 5; k++) {
                    float amp = sw / (float)k;
                    s1 += amp * sinf(6.283185f * f * (float)k * t);
                    s2 += amp * sinf(6.283185f * f * 1.004f * (float)k * t);
                }
                sl += s1 * 0.22f; sr += s2 * 0.22f;
            }
            sl = tanhf(sl); sr = tanhf(sr);
            break;
        }
        case 4: { /* VOCAL CHOIR */
            float v = 0.5f + 0.5f * sinf(6.283185f * 0.25f * t);
            float f_form = 480.0f + v * 520.0f;
            for (int h = 0; h < 4; h++) {
                float f = chord_c9[h + 1];
                float carrier = sinf(6.283185f * f * t) + 0.45f * sinf(6.283185f * f_form * t) * sinf(6.283185f * f * t);
                sl += carrier * 0.24f;
                sr += sinf(6.283185f * f * 1.005f * t + 0.4f) * 0.24f + carrier * 0.14f;
            }
            sl = tanhf(sl * 0.75f); sr = tanhf(sr * 0.75f);
            break;
        }
        case 5: { /* CRYSTAL HARP */
            for (int h = 0; h < 8; h++) {
                float th = t - (float)h * 0.45f;
                if (th < 0.0f) continue;
                float e = expf(-th * 2.2f);
                float v = (sinf(6.283185f * harp_f[h] * th) + 0.35f * sinf(6.283185f * harp_f[h] * 2.0f * th) * e) * e * 0.42f;
                float pan = (h & 1) ? 0.75f : 0.25f;
                sl += v * (1.0f - pan); sr += v * pan;
            }
            break;
        }
        case 6: { /* CINEMA DRONE */
            float f0 = 65.41f;
            float sub = sinf(6.283185f * f0 * t) * 0.5f + sinf(6.283185f * f0 * 1.5f * t) * 0.28f;
            float shimmer = sinf(6.283185f * f0 * 4.01f * t + 1.8f * sinf(6.283185f * 0.5f * t)) * 0.22f;
            sl = tanhf(sub + shimmer);
            sr = tanhf(sub - shimmer * 0.9f + sinf(6.283185f * f0 * 2.005f * t) * 0.25f);
            break;
        }
        case 7:
        default: { /* WARM RHODES */
            for (int h = 0; h < 5; h++) {
                float f = chord_c9[h];
                float e = expf(-t * 0.45f);
                float tine = sinf(6.283185f * f * 7.0f * t) * expf(-t * 5.0f) * 0.14f;
                float body = sinf(6.283185f * f * t + 0.3f * e * sinf(6.283185f * f * t)) * e;
                float trem = 0.85f + 0.15f * sinf(6.283185f * 3.5f * t + (float)h);
                sl += (body + tine) * trem * 0.22f;
                sr += (body + tine) * (1.7f - trem) * 0.22f;
            }
            sl = tanhf(sl); sr = tanhf(sr);
            break;
        }
        }
        tl[i] = sl * env_fade;
        tr[i] = sr * env_fade;
    }

    p4_granular_load_float(&s_gran, tl, tr, GRAN_SYNTH_LEN);
    heap_caps_free(tl);
    heap_caps_free(tr);

    s_st.src_is_sd   = false;
    s_st.builtin_idx = idx;
    snprintf(s_st.src_name, sizeof(s_st.src_name), "%s", s_builtin_names[idx]);
    s_loop_start = 0.0f; s_loop_end = 1.0f;
}

void gran_engine_init(uint32_t sample_rate)
{
    s_sr     = sample_rate ? (float)sample_rate : 48000.0f;
    s_inv_sr = 1.0f / s_sr;

    memset(&s_st, 0, sizeof(s_st));
    s_st.page       = GRAN_PAGE_CLOUD;
    s_st.pos        = 0.25f;
    s_st.size       = 0.38f;
    s_st.density    = 0.52f;
    s_st.spray      = 0.18f;
    s_st.pitch      = 0.50f;
    s_st.pitch_jit  = 0.00f;
    s_st.tilt       = 0.50f;
    s_st.rev_prob   = 0.15f;
    s_st.oct_prob   = 0.18f;
    s_st.spread     = 0.78f;
    s_st.scan       = 0.56f;
    s_st.sub_mix    = 0.22f;
    s_st.window     = P4_GRAIN_WIN_HANN;
    s_st.scale      = P4_GRAIN_SCALE_MIN_PENT;
    s_st.hold       = true;  /* Ready to play ambient cloud immediately on boot! */
    s_st.freeze     = true;
    s_st.flt_mode   = GRAN_FLT_LP;
    s_st.cutoff     = 0.82f;
    s_st.reso       = 0.22f;
    s_st.attack     = 0.22f;
    s_st.decay      = 0.35f;
    s_st.sustain    = 0.85f;
    s_st.release    = 0.45f;
    s_st.lfo1_wave  = GRAN_LFO_SIN;
    s_st.lfo1_target= GRAN_MOD_POS;
    s_st.lfo1_rate  = 0.18f;
    s_st.lfo1_depth = 0.18f;
    s_st.lfo2_wave  = GRAN_LFO_TRI;
    s_st.lfo2_target= GRAN_MOD_CUTOFF;
    s_st.lfo2_rate  = 0.25f;
    s_st.lfo2_depth = 0.12f;
    s_st.chorus_mix = 0.32f;
    s_st.dly_time   = 0.42f;
    s_st.dly_fb     = 0.42f;
    s_st.dly_mix    = 0.24f;
    s_st.rev_mode   = GRAN_REV_SHIMMER;
    s_st.rev_size   = 0.68f;
    s_st.rev_mix    = 0.36f;
    s_st.volume     = 0.92f;
    s_st.gain       = 0.30f;

    ESP_ERROR_CHECK(p4_granular_init_stereo(&s_gran, s_sr, GRAN_MAX_SEC));
    p4_granular_poly_init(&s_poly, &s_gran);

    /* Allocate stereo delay & shimmer reverb buffers in PSRAM */
    s_dly_l    = (float *)heap_caps_calloc(FX_DLY_LEN,  sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_dly_r    = (float *)heap_caps_calloc(FX_DLY_LEN,  sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_shim_buf = (float *)heap_caps_calloc(FX_SHIM_LEN, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    for (int c = 0; c < FX_REV_COMBS; c++) {
        s_comb_l[c].len = s_clens_l[c];
        s_comb_l[c].buf = (float *)heap_caps_calloc(s_clens_l[c], sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_comb_r[c].len = s_clens_r[c];
        s_comb_r[c].buf = (float *)heap_caps_calloc(s_clens_r[c], sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    for (int a = 0; a < FX_REV_APS; a++) {
        s_ap_l[a].len = s_alens_l[a];
        s_ap_l[a].buf = (float *)heap_caps_calloc(s_alens_l[a], sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        s_ap_r[a].len = s_alens_r[a];
        s_ap_r[a].buf = (float *)heap_caps_calloc(s_alens_r[a], sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    synthesize_builtin_source(0);
    sync_granular_params(0, 0, 0, 0, 0, 0);
}

void gran_engine_scan_sd(void)
{
    int n = p4_sd_scan_wav_dir("/sdcard/samples", s_sd_wavs, GRAN_MAX_SD_WAVS, 12 * 1024 * 1024);
    if (n > 0) {
        s_num_sd_wavs    = (uint8_t)n;
        s_st.num_sd_wavs = s_num_sd_wavs;
        ESP_LOGI(TAG, "Loaded %d microSD WAV grain sources from /sdcard/samples", n);
        gran_engine_select_sd_wav(0);
    } else {
        s_num_sd_wavs    = 0;
        s_st.num_sd_wavs = 0;
        ESP_LOGI(TAG, "No SD WAVs found — using 8 built-in stereo granular sources");
    }
}

void gran_engine_select_builtin(uint8_t idx)
{
    if (idx >= GRAN_NUM_BUILTIN_SRCS) idx = 0;
    synthesize_builtin_source(idx);
    char msg[36];
    snprintf(msg, sizeof(msg), "SRC: %s", s_builtin_names[idx]);
    gran_engine_toast(msg);
}

void gran_engine_select_sd_wav(uint8_t idx)
{
    if (idx >= s_num_sd_wavs) return;
    const p4_wav_sample_t *w = &s_sd_wavs[idx];
    if (!w->loaded || !w->pcm || w->num_frames < 256u) return;
    p4_granular_load_float(&s_gran, w->pcm, w->pcm, w->num_frames);
    s_st.src_is_sd = true;
    s_st.sd_idx    = idx;
    snprintf(s_st.src_name, sizeof(s_st.src_name), "SD: %s", w->name);
    s_loop_start = 0.0f; s_loop_end = 1.0f;
    char msg[36];
    snprintf(msg, sizeof(msg), "SD: %.28s", w->name);
    gran_engine_toast(msg);
}

void gran_engine_step_slice(void)
{
    s_st.slice_idx = (uint8_t)((s_st.slice_idx + 1u) % 9u);
    if (s_st.slice_idx == 0) {
        s_loop_start = 0.0f; s_loop_end = 1.0f;
        gran_engine_toast("LOOP: FULL SAMPLE");
    } else {
        float w = 0.125f;
        s_loop_start = (float)(s_st.slice_idx - 1u) * w;
        s_loop_end   = s_loop_start + w;
        char msg[32];
        snprintf(msg, sizeof(msg), "SLICE %u / 8", (unsigned)s_st.slice_idx);
        gran_engine_toast(msg);
    }
}

void gran_engine_randomize(void)
{
    s_st.pos       = 0.10f + fabsf(rand_bipolar()) * 0.75f;
    s_st.size      = 0.15f + fabsf(rand_bipolar()) * 0.65f;
    s_st.density   = 0.30f + fabsf(rand_bipolar()) * 0.55f;
    s_st.spray     = 0.08f + fabsf(rand_bipolar()) * 0.45f;
    s_st.pitch_jit = 0.10f + fabsf(rand_bipolar()) * 0.55f;
    s_st.rev_prob  = fabsf(rand_bipolar()) * 0.55f;
    s_st.oct_prob  = fabsf(rand_bipolar()) * 0.45f;
    s_st.window    = (p4_grain_window_t)((s_rng >> 12) % P4_GRAIN_WIN_COUNT);
    s_st.scale     = (p4_grain_scale_t)(2 + ((s_rng >> 16) % (P4_GRAIN_SCALE_COUNT - 2)));
    gran_engine_toast("CLOUD SEEDED!");
}

void gran_engine_set_page(gran_page_t page) { if (page < GRAN_NUM_PAGES) s_st.page = page; }
void gran_engine_set_window(p4_grain_window_t win) { if (win < P4_GRAIN_WIN_COUNT) s_st.window = win; }
void gran_engine_set_scale(p4_grain_scale_t sc) { if (sc < P4_GRAIN_SCALE_COUNT) s_st.scale = sc; }
void gran_engine_set_flt_mode(gran_flt_mode_t m) { s_st.flt_mode = m; }
void gran_engine_set_rev_mode(gran_rev_mode_t m) { s_st.rev_mode = m; }

void gran_engine_set_lfo(int lfo_idx, gran_lfo_wave_t wave, gran_mod_target_t tgt)
{
    if (lfo_idx == 0) { s_st.lfo1_wave = wave; s_st.lfo1_target = tgt; }
    else              { s_st.lfo2_wave = wave; s_st.lfo2_target = tgt; }
}

void gran_engine_set_loop(float start_norm, float end_norm)
{
    s_loop_start = clampf(start_norm, 0.0f, 0.92f);
    s_loop_end   = clampf(end_norm, s_loop_start + 0.05f, 1.0f);
}

const char *gran_engine_get_builtin_name(uint8_t idx)
{
    return (idx < GRAN_NUM_BUILTIN_SRCS) ? s_builtin_names[idx] : "";
}

const char *gran_engine_get_sd_name(uint8_t idx)
{
    return (idx < s_num_sd_wavs) ? s_sd_wavs[idx].name : "";
}

void gran_engine_handle_ctrl(uint16_t id, float val)
{
    val = clampf(val, 0.0f, 1.0f);
    switch (id) {
    case GCTRL_POS:       s_st.pos        = val; break;
    case GCTRL_SIZE:      s_st.size       = val; break;
    case GCTRL_DENSITY:   s_st.density    = val; break;
    case GCTRL_SPRAY:     s_st.spray      = val; break;
    case GCTRL_PITCH:     s_st.pitch      = val; break;
    case GCTRL_PITCH_JIT: s_st.pitch_jit  = val; break;
    case GCTRL_TILT:      s_st.tilt       = val; break;
    case GCTRL_REV_PROB:  s_st.rev_prob   = val; break;
    case GCTRL_OCT_PROB:  s_st.oct_prob   = val; break;
    case GCTRL_SPREAD:    s_st.spread     = val; break;
    case GCTRL_SCAN:      s_st.scan       = val; break;
    case GCTRL_SUB_MIX:   s_st.sub_mix    = val; break;
    case GCTRL_CUTOFF:    s_st.cutoff     = val; break;
    case GCTRL_RESO:      s_st.reso       = val; break;
    case GCTRL_ATTACK:    s_st.attack     = val; break;
    case GCTRL_DECAY:     s_st.decay      = val; break;
    case GCTRL_SUSTAIN:   s_st.sustain    = val; break;
    case GCTRL_RELEASE:   s_st.release    = val; break;
    case GCTRL_LFO1_RATE: s_st.lfo1_rate  = val; break;
    case GCTRL_LFO1_DEPTH:s_st.lfo1_depth = val; break;
    case GCTRL_LFO2_RATE: s_st.lfo2_rate  = val; break;
    case GCTRL_LFO2_DEPTH:s_st.lfo2_depth = val; break;
    case GCTRL_CHORUS_MIX:s_st.chorus_mix = val; break;
    case GCTRL_DLY_TIME:  s_st.dly_time   = val; break;
    case GCTRL_DLY_FB:    s_st.dly_fb     = val; break;
    case GCTRL_DLY_MIX:   s_st.dly_mix    = val; break;
    case GCTRL_REV_SIZE:  s_st.rev_size   = val; break;
    case GCTRL_REV_MIX:   s_st.rev_mix    = val; break;
    case GCTRL_VOLUME:
        s_st.volume = val;
        p4_audio_set_volume((uint8_t)(val * 100.0f + 0.5f));
        break;
    case GCTRL_GAIN:
        s_st.gain = val;
        p4_audio_set_gain(1.0f + val * 4.0f);
        break;
    case GCTRL_HOLD:
        s_st.hold = (val > 0.5f);
        gran_engine_toast(s_st.hold ? "DRONE HOLD: ON" : "DRONE HOLD: OFF");
        break;
    case GCTRL_FREEZE:
        s_st.freeze = (val > 0.5f);
        gran_engine_toast(s_st.freeze ? "CLOUD FROZEN" : "LIVE BUFFER");
        break;
    default: break;
    }
}

void gran_engine_get_snapshot(gran_snapshot_t *out)
{
    if (!out) return;
    *out = s_st;
    p4_granular_get_vis(&s_gran, &out->vis);
    if (s_st.toast_ticks > 0) s_st.toast_ticks--;
}

void gran_engine_render(float *out_l, float *out_r, size_t nframes,
                        const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t e = 0; e < num_events; e++) {
        if (events[e].type == P4_EVT_NOTE_ON) {
            p4_granular_poly_note_on(&s_poly, (uint8_t)events[e].id, events[e].value);
            s_sub_freq = 440.0f * powf(2.0f, ((float)events[e].id - 69.0f - 12.0f) / 12.0f);
            s_sub_env  = 1.0f;
        } else if (events[e].type == P4_EVT_NOTE_OFF) {
            p4_granular_poly_note_off(&s_poly, (uint8_t)events[e].id);
        }
    }

    /* Block-rate LFO 1 & LFO 2 modulation */
    float dt = (float)nframes * s_inv_sr;
    float l1 = eval_lfo(s_st.lfo1_wave, &s_lfo1_ph, &s_lfo1_sh, 0.08f + s_st.lfo1_rate * s_st.lfo1_rate * 12.0f, dt) * s_st.lfo1_depth * 0.40f;
    float l2 = eval_lfo(s_st.lfo2_wave, &s_lfo2_ph, &s_lfo2_sh, 0.08f + s_st.lfo2_rate * s_st.lfo2_rate * 12.0f, dt) * s_st.lfo2_depth * 0.40f;

    float mod[GRAN_MOD_TARGET_COUNT] = {0};
    if (s_st.lfo1_target < GRAN_MOD_TARGET_COUNT) mod[s_st.lfo1_target] += l1;
    if (s_st.lfo2_target < GRAN_MOD_TARGET_COUNT) mod[s_st.lfo2_target] += l2;

    sync_granular_params(mod[GRAN_MOD_POS], mod[GRAN_MOD_SIZE], mod[GRAN_MOD_DENS],
                         mod[GRAN_MOD_SPRAY], mod[GRAN_MOD_PITCH], mod[GRAN_MOD_REV]);

    /* 1. Render 32-grain polyphonic stereo cloud */
    p4_granular_poly_process(&s_poly, NULL, NULL, out_l, out_r, (uint32_t)nframes);

    /* 2. Sub-Oscillator Anchor + Stereo SVF + Juno Chorus + Delay + Shimmer Reverb */
    float cut = clampf(s_st.cutoff + mod[GRAN_MOD_CUTOFF], 0.02f, 1.0f);
    float f = 0.022f + cut * cut * 0.72f;
    float q = 0.92f - s_st.reso * 0.80f;
    uint32_t dly_samps = (uint32_t)((0.070f + s_st.dly_time * 0.730f) * s_sr);
    if (dly_samps < 256u) dly_samps = 256u;
    if (dly_samps >= FX_DLY_LEN - 16u) dly_samps = FX_DLY_LEN - 16u;
    float dly_fb  = s_st.dly_fb * 0.84f;
    float rev_g   = 0.66f + s_st.rev_size * 0.28f;
    float rev_dmp = (s_st.rev_mode == GRAN_REV_CLOUD) ? 0.20f : 0.34f;
    float sub_g   = s_st.sub_mix * 0.32f;

    for (size_t i = 0; i < nframes; i++) {
        float l = out_l[i];
        float r = out_r[i];

        /* Sub-osc anchor */
        if (sub_g > 0.005f) {
            float sub_tgt = s_st.hold ? 0.65f : 0.0f;
            for (int v = 0; v < P4_GRANULAR_POLY_VOICES; v++) {
                if (s_poly.voices[v].active && s_poly.voices[v].env > sub_tgt) sub_tgt = s_poly.voices[v].env;
            }
            s_sub_env += 0.004f * (sub_tgt - s_sub_env);
            s_sub_ph += s_sub_freq * s_inv_sr;
            if (s_sub_ph >= 1.0f) s_sub_ph -= 1.0f;
            float sub = p4_fast_sin_turns(s_sub_ph) * s_sub_env * sub_g;
            l += sub; r += sub;
        }

        /* Stereo SVF Filter (LP / BP / HP) */
        float hp_l = l - s_svf_lp_l - q * s_svf_bp_l;
        s_svf_bp_l = flush_dn(p4_fast_tanhf(s_svf_bp_l + f * hp_l));
        s_svf_lp_l = flush_dn(s_svf_lp_l + f * s_svf_bp_l);
        float hp_r = r - s_svf_lp_r - q * s_svf_bp_r;
        s_svf_bp_r = flush_dn(p4_fast_tanhf(s_svf_bp_r + f * hp_r));
        s_svf_lp_r = flush_dn(s_svf_lp_r + f * s_svf_bp_r);

        if (s_st.flt_mode == GRAN_FLT_LP)      { l = s_svf_lp_l; r = s_svf_lp_r; }
        else if (s_st.flt_mode == GRAN_FLT_BP) { l = s_svf_bp_l * 1.4f; r = s_svf_bp_r * 1.4f; }
        else                                   { l = hp_l; r = hp_r; }

        /* Dual-Voice Stereo Juno Chorus */
        if (s_st.chorus_mix > 0.01f) {
            s_chor_l[s_chor_idx] = l;
            s_chor_r[s_chor_idx] = r;
            s_chor_ph1 += 0.55f * s_inv_sr; if (s_chor_ph1 >= 1.0f) s_chor_ph1 -= 1.0f;
            s_chor_ph2 += 0.34f * s_inv_sr; if (s_chor_ph2 >= 1.0f) s_chor_ph2 -= 1.0f;
            uint32_t dl = (uint32_t)(300.0f + p4_fast_sin_turns(s_chor_ph1) * 180.0f);
            uint32_t dr = (uint32_t)(340.0f + p4_fast_sin_turns(s_chor_ph2) * 180.0f);
            float cl = s_chor_l[(s_chor_idx - dl) & (FX_CHOR_LEN - 1u)];
            float cr = s_chor_r[(s_chor_idx - dr) & (FX_CHOR_LEN - 1u)];
            s_chor_idx = (s_chor_idx + 1u) & (FX_CHOR_LEN - 1u);
            float cm = s_st.chorus_mix;
            l = l * (1.0f - cm * 0.4f) + cl * cm * 0.85f;
            r = r * (1.0f - cm * 0.4f) + cr * cm * 0.85f;
        }

        /* Stereo Ping-Pong Delay */
        if (s_dly_l && s_dly_r && s_st.dly_mix > 0.01f) {
            uint32_t ridx = (s_dly_idx + FX_DLY_LEN - dly_samps) % FX_DLY_LEN;
            float dl = flush_dn(s_dly_l[ridx]);
            float dr = flush_dn(s_dly_r[ridx]);
            s_dly_lp_l = flush_dn(s_dly_lp_l + 0.45f * (dl - s_dly_lp_l));
            s_dly_lp_r = flush_dn(s_dly_lp_r + 0.45f * (dr - s_dly_lp_r));
            s_dly_l[s_dly_idx] = p4_fast_tanhf(l + s_dly_lp_r * dly_fb);
            s_dly_r[s_dly_idx] = p4_fast_tanhf(r + s_dly_lp_l * dly_fb);
            s_dly_idx = (s_dly_idx + 1u) % FX_DLY_LEN;
            l += s_dly_lp_l * s_st.dly_mix;
            r += s_dly_lp_r * s_st.dly_mix;
        }

        /* Hall / Shimmer / Cloud Stereo Reverb */
        if (s_comb_l[0].buf && s_st.rev_mix > 0.01f) {
            float in_m = 0.5f * (l + r);
            float shim = 0.0f;
            if (s_st.rev_mode == GRAN_REV_SHIMMER && s_shim_buf) {
                s_shim_buf[s_shim_w] = in_m;
                s_shim_w = (s_shim_w + 1u) & (FX_SHIM_LEN - 1u);
                s_shim_r1 += 2.0f; if (s_shim_r1 >= (float)FX_SHIM_LEN) s_shim_r1 -= (float)FX_SHIM_LEN;
                s_shim_r2 += 2.0f; if (s_shim_r2 >= (float)FX_SHIM_LEN) s_shim_r2 -= (float)FX_SHIM_LEN;
                float d1 = (float)((s_shim_w + FX_SHIM_LEN - (uint32_t)s_shim_r1) & (FX_SHIM_LEN - 1u)) / (float)FX_SHIM_LEN;
                float w1 = 1.0f - fabsf(2.0f * d1 - 1.0f);
                shim = (s_shim_buf[(uint32_t)s_shim_r1] * w1 + s_shim_buf[(uint32_t)s_shim_r2] * (1.0f - w1)) * 0.55f;
            }
            float tin = in_m + shim;
            float rl = 0.0f, rr = 0.0f;
            for (int c = 0; c < FX_REV_COMBS; c++) {
                float yl = flush_dn(s_comb_l[c].buf[s_comb_l[c].idx]);
                s_comb_l[c].lp = flush_dn(yl * (1.0f - rev_dmp) + s_comb_l[c].lp * rev_dmp);
                s_comb_l[c].buf[s_comb_l[c].idx] = p4_fast_tanhf(tin + s_comb_l[c].lp * rev_g);
                if (++s_comb_l[c].idx >= s_comb_l[c].len) s_comb_l[c].idx = 0;
                rl += yl;

                float yr = flush_dn(s_comb_r[c].buf[s_comb_r[c].idx]);
                s_comb_r[c].lp = flush_dn(yr * (1.0f - rev_dmp) + s_comb_r[c].lp * rev_dmp);
                s_comb_r[c].buf[s_comb_r[c].idx] = p4_fast_tanhf(tin + s_comb_r[c].lp * rev_g);
                if (++s_comb_r[c].idx >= s_comb_r[c].len) s_comb_r[c].idx = 0;
                rr += yr;
            }
            rl *= 0.25f; rr *= 0.25f;
            for (int a = 0; a < FX_REV_APS; a++) {
                float dl = flush_dn(s_ap_l[a].buf[s_ap_l[a].idx]);
                float vl = flush_dn(rl + dl * 0.55f);
                s_ap_l[a].buf[s_ap_l[a].idx] = vl;
                rl = dl - vl * 0.55f;
                if (++s_ap_l[a].idx >= s_ap_l[a].len) s_ap_l[a].idx = 0;

                float dr = flush_dn(s_ap_r[a].buf[s_ap_r[a].idx]);
                float vr = flush_dn(rr + dr * 0.55f);
                s_ap_r[a].buf[s_ap_r[a].idx] = vr;
                rr = dr - vr * 0.55f;
                if (++s_ap_r[a].idx >= s_ap_r[a].len) s_ap_r[a].idx = 0;
            }
            l += rl * s_st.rev_mix * 0.90f;
            r += rr * s_st.rev_mix * 0.90f;
        }

        out_l[i] = p4_fast_tanhf(l * 1.35f);
        out_r[i] = p4_fast_tanhf(r * 1.35f);
    }
}
