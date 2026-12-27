/**
 * @file main.c
 * @brief P4-CHOP — Layer 1 SDK Sample Slicer, WSOLA Time-Stretcher & Live Resampling Workstation.
 *
 * Showcases all 6 Layer 1 sample-manipulation modules:
 *   1. p4_slicer.h       — Auto transient detection + 16-pad MPC grid slicing w/ choke groups
 *   2. p4_timestretch.h  — Real-time WSOLA independent tempo stretch (0.5x..2.0x) & pitch (-12..+12 st)
 *   3. p4_sample_edit.h  — Reverse, Peak Normalize, DC Removal, Crossfade Loop Stitch, Zero-Crossing Snap
 *   4. p4_wav_peaks.h    — 60 FPS cached RGB565 waveform display with slice markers & playhead
 *   5. p4_loop_fx.h      — BPM-synced Beat-Repeat Stutter (1/8..1/32), Tape-Stop Brake, Ping-Pong & Touch Scrub
 *   6. p4_resample.h     — SP-404-style internal bus resampling back into PSRAM for instant re-slicing
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_splash.h"
#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_sample_edit.h"
#include "p4synth/p4_slicer.h"
#include "p4synth/p4_timestretch.h"
#include "p4synth/p4_wav_peaks.h"
#include "p4synth/p4_loop_fx.h"
#include "p4synth/p4_resample.h"

static const char *TAG = "p4_chop";

#define CHOP_SR         48000U
#define CHOP_BUF_FRAMES (CHOP_SR * 4U) /* 4-second mono float32 sample workspace in PSRAM */
#define CHOP_BREAK_LEN  (CHOP_SR * 2U) /* 2.0 s = 1 bar @ 120 BPM */

/* Layer 1 Control IDs */
enum {
    CTRL_LOOP_PLAY  = 400,
    CTRL_AUTO_SLICE = 401,
    CTRL_GRID_16    = 402,
    CTRL_RESAMPLE   = 403,
    CTRL_STRETCH    = 410, /* 0..1 -> 0.5x .. 2.0x WSOLA speed */
    CTRL_PITCH      = 411, /* 0..1 -> -12 .. +12 semitones */
    CTRL_SENS       = 412, /* 0..1 -> transient detection sensitivity */
    CTRL_STUT_8     = 420,
    CTRL_STUT_16    = 421,
    CTRL_STUT_32    = 422,
    CTRL_TAPE_STOP  = 423,
    CTRL_PING_PONG  = 424,
    CTRL_EDIT_REV   = 430,
    CTRL_EDIT_NORM  = 431,
    CTRL_EDIT_XFADE = 432,
    CTRL_RELOAD     = 433,
    CTRL_SMP_PREV   = 434,
    CTRL_SMP_NEXT   = 435,
    CTRL_VOLUME     = 114,
};

#define CHOP_NUM_FACTORY 4

/* Global P4-CHOP Engine State */
static float            *s_sample_buf = NULL;
static uint32_t          s_sample_len = 0;
static p4_slicer_t       s_slicer;
static p4_timestretch_t  s_stretch;
static p4_wav_peaks_t    s_peaks;
static p4_loop_fx_t      s_loop_fx;
static p4_resample_t     s_resample;

static p4_wav_sample_t   s_sd_samples[P4_SD_MAX_SAMPLES];
static int               s_sd_count     = 0;
static int               s_cur_sample   = 0;
static uint32_t          s_resamp_count = 0;
static char              s_sample_name[40] = "FAC: BREAK+CHORD";

static volatile float    s_stretch_norm = 0.333f; /* 1.0x */
static volatile float    s_pitch_norm   = 0.50f;  /* 0 st */
static volatile float    s_sens_norm    = 0.55f;
static volatile int      s_active_slice = -1;
static volatile uint8_t  s_stutter_mode = P4_STUTTER_OFF;
static volatile bool     s_tape_stop    = false;
static volatile bool     s_ping_pong    = false;
static char              s_toast[40]    = "P4-CHOP READY";
static int               s_toast_ticks  = 45;

static void set_toast(const char *msg)
{
    snprintf(s_toast, sizeof(s_toast), "%.39s", msg);
    s_toast_ticks = 45;
}

static void rebuild_sample_views(bool auto_transients)
{
    p4_wav_peaks_build(&s_peaks, s_sample_buf, s_sample_len);
    p4_slicer_init(&s_slicer, s_sample_buf, s_sample_len, (float)CHOP_SR);
    if (auto_transients) {
        uint8_t n = p4_slicer_slice_transients(&s_slicer, s_sens_norm, 65.0f, 16, 1);
        char b[40]; snprintf(b, sizeof(b), "AUTO-SLICED: %u CHOPS", (unsigned)n);
        set_toast(b);
    } else {
        p4_slicer_slice_grid(&s_slicer, 16, 1);
        set_toast("GRID-16 SLICED!");
    }
    bool was_playing = s_stretch.playing;
    p4_timestretch_init(&s_stretch, s_sample_buf, s_sample_len, (float)CHOP_SR);
    p4_timestretch_set(&s_stretch, 0.5f + s_stretch_norm * 1.5f, (s_pitch_norm - 0.5f) * 24.0f);
    if (was_playing) p4_timestretch_seek(&s_stretch, 0.0f, true);
}

/* Synthesize one of 4 built-in 120 BPM 1-bar factory loops into PSRAM */
static void generate_factory_loop(int idx)
{
    if (!s_sample_buf) return;
    s_sample_len = CHOP_BREAK_LEN;
    memset(s_sample_buf, 0, s_sample_len * sizeof(float));

    const uint32_t step_len = CHOP_BREAK_LEN / 16U;
    uint32_t rng = 0x13579BDFU ^ (uint32_t)(idx * 2654435761U);

    if (idx == 0) {
        /* 0: Punchy studio drum break + Cm9 chord stabs */
        snprintf(s_sample_name, sizeof(s_sample_name), "FAC: BREAK+CHORD");
        for (uint32_t i = 0; i < s_sample_len; i++) {
            uint32_t step = i / step_len;
            uint32_t loc  = i % step_len;
            float t = (float)loc / (float)CHOP_SR;
            float s = 0.0f;

            if (step == 0 || step == 6 || step == 8 || step == 10) {
                float env = expf(-t * 14.0f);
                float f = 48.0f + 130.0f * expf(-t * 42.0f);
                s += p4_fast_tanhf(p4_fast_sin_turns(f * t) * 1.8f) * env * 0.78f;
            }
            if (step == 4 || step == 12) {
                rng = rng * 1664525U + 1013904223U;
                float n = ((float)((int32_t)(rng >> 8) - 8388608) / 8388608.0f);
                float env = expf(-t * 18.0f);
                s += (p4_fast_sin_turns(185.0f * t) * expf(-t * 26.0f) * 0.45f + n * env * 0.55f);
            }
            {
                rng = rng * 1664525U + 1013904223U;
                float n = ((float)((int32_t)(rng >> 8) - 8388608) / 8388608.0f);
                float h_dec = (step % 4 == 2) ? 16.0f : 48.0f;
                s += n * expf(-t * h_dec) * 0.16f;
            }
            if (step == 0 || step == 8) {
                float gt = (float)(i - step * step_len) / (float)CHOP_SR;
                float cenv = expf(-gt * 4.5f) * 0.14f;
                const float freqs[4] = { 261.63f, 311.13f, 392.00f, 466.16f };
                for (int c = 0; c < 4; c++) s += p4_fast_sin_turns(freqs[c] * gt) * cenv;
            }
            s_sample_buf[i] = p4_fast_tanhf(s);
        }
    } else if (idx == 1) {
        /* 1: Acid 303 bassline + 909 four-on-the-floor */
        snprintf(s_sample_name, sizeof(s_sample_name), "FAC: ACID 303");
        const float notes[16] = {
            65.41f, 65.41f, 130.81f, 77.78f, 65.41f, 98.00f, 65.41f, 116.54f,
            65.41f, 65.41f, 155.56f, 130.81f, 98.00f, 77.78f, 116.54f, 98.00f
        };
        float lp = 0.0f, bp = 0.0f, phase = 0.0f;
        for (uint32_t i = 0; i < s_sample_len; i++) {
            uint32_t step = i / step_len;
            uint32_t loc  = i % step_len;
            float t = (float)loc / (float)CHOP_SR;
            float s = 0.0f;

            /* 909 kick on 0, 4, 8, 12 */
            if ((step & 3U) == 0) {
                float f = 46.0f + 165.0f * expf(-t * 48.0f);
                s += p4_fast_tanhf(p4_fast_sin_turns(f * t) * 2.2f) * expf(-t * 13.0f) * 0.72f;
            }
            /* Offbeat open hat */
            if ((step & 3U) == 2) {
                rng = rng * 1664525U + 1013904223U;
                float n = ((float)((int32_t)(rng >> 8) - 8388608) / 8388608.0f);
                s += n * expf(-t * 14.0f) * 0.24f;
            }
            /* Resonant 303 sawtooth bass */
            phase += notes[step] / (float)CHOP_SR;
            if (phase >= 1.0f) phase -= 1.0f;
            float saw = 2.0f * phase - 1.0f;
            float accent = (step == 2 || step == 10 || step == 14) ? 1.0f : 0.45f;
            float cut = 0.04f + 0.34f * accent * expf(-t * 18.0f);
            float hp = saw - lp - 0.38f * bp;
            bp += cut * hp;
            lp += cut * bp;
            s += p4_fast_tanhf(lp * 2.6f) * expf(-t * 6.5f) * 0.55f;
            s_sample_buf[i] = p4_fast_tanhf(s);
        }
    } else if (idx == 2) {
        /* 2: Lo-Fi Rhodes chord progression + dusty rimshot */
        snprintf(s_sample_name, sizeof(s_sample_name), "FAC: LOFI RHODES");
        const float chords[4][4] = {
            { 293.66f, 349.23f, 440.00f, 523.25f }, /* Dm7 */
            { 246.94f, 329.63f, 392.00f, 440.00f }, /* G13 */
            { 261.63f, 329.63f, 392.00f, 493.88f }, /* Cmaj7 */
            { 220.00f, 277.18f, 329.63f, 392.00f }, /* A7 */
        };
        for (uint32_t i = 0; i < s_sample_len; i++) {
            uint32_t step = i / step_len;
            uint32_t loc  = i % step_len;
            uint32_t bar_q = step / 4U;
            float t = (float)loc / (float)CHOP_SR;
            float ct = (float)(i - bar_q * (step_len * 4U)) / (float)CHOP_SR;
            float s = 0.0f;

            /* Warm tine EP chord with gentle tremolo */
            float trem = 0.85f + 0.15f * p4_fast_sin_turns(4.5f * ((float)i / (float)CHOP_SR));
            float env = expf(-ct * 3.2f) * trem;
            for (int c = 0; c < 4; c++) {
                float f = chords[bar_q][c];
                s += (p4_fast_sin_turns(f * ct) + 0.25f * p4_fast_sin_turns(f * 2.0f * ct) * expf(-ct * 12.0f)) * env * 0.16f;
            }
            /* Soft kick & dusty rimshot */
            if (step == 0 || step == 7 || step == 10) {
                s += p4_fast_sin_turns((52.0f + 70.0f * expf(-t * 32.0f)) * t) * expf(-t * 15.0f) * 0.58f;
            }
            if (step == 4 || step == 12) {
                s += p4_fast_sin_turns(620.0f * t) * expf(-t * 55.0f) * 0.42f;
            }
            rng = rng * 1664525U + 1013904223U;
            if ((rng & 0x7FFU) == 0U) s += 0.18f; /* Vinyl crackle pop */
            s_sample_buf[i] = p4_fast_tanhf(s);
        }
    } else {
        /* 3: FM Perc + 808 Sub Glide */
        snprintf(s_sample_name, sizeof(s_sample_name), "FAC: FM PERC+808");
        for (uint32_t i = 0; i < s_sample_len; i++) {
            uint32_t step = i / step_len;
            uint32_t loc  = i % step_len;
            float t = (float)loc / (float)CHOP_SR;
            float s = 0.0f;

            /* Deep 808 sub hits on 0, 6, 11 */
            if (step == 0 || step == 6 || step == 11) {
                float base_f = (step == 11) ? 55.0f : 43.65f;
                float f = base_f + 95.0f * expf(-t * 36.0f);
                s += p4_fast_tanhf(p4_fast_sin_turns(f * t) * 1.6f) * expf(-t * 5.2f) * 0.72f;
            }
            /* Metallic 2-op FM perc on syncopated 16ths */
            if (step == 2 || step == 4 || step == 9 || step == 12 || step == 14) {
                float car = (step == 4 || step == 12) ? 310.0f : 540.0f;
                float mod = p4_fast_sin_turns(car * 2.71f * t) * 2.4f * expf(-t * 32.0f);
                s += p4_fast_sin_turns(car * t + mod * 0.16f) * expf(-t * 24.0f) * 0.48f;
            }
            /* Crisp hi-hat ticks */
            if ((step & 1U) == 1U) {
                rng = rng * 1664525U + 1013904223U;
                float n = ((float)((int32_t)(rng >> 8) - 8388608) / 8388608.0f);
                s += n * expf(-t * 58.0f) * 0.18f;
            }
            s_sample_buf[i] = p4_fast_tanhf(s);
        }
    }

    p4_sample_remove_dc(s_sample_buf, s_sample_len);
    p4_sample_normalize_peak(s_sample_buf, s_sample_len, 0.92f);
    rebuild_sample_views(true);
}

static int total_sample_count(void)
{
    return CHOP_NUM_FACTORY + s_sd_count;
}

static void select_sample(int idx)
{
    int total = total_sample_count();
    if (total <= 0) return;
    while (idx < 0) idx += total;
    idx %= total;
    s_cur_sample = idx;

    if (idx < CHOP_NUM_FACTORY) {
        generate_factory_loop(idx);
    } else {
        const p4_wav_sample_t *wav = &s_sd_samples[idx - CHOP_NUM_FACTORY];
        if (wav->loaded && wav->pcm && wav->num_frames > 0) {
            s_sample_len = (wav->num_frames < CHOP_BUF_FRAMES) ? wav->num_frames : CHOP_BUF_FRAMES;
            memcpy(s_sample_buf, wav->pcm, s_sample_len * sizeof(float));
            snprintf(s_sample_name, sizeof(s_sample_name), "SD: %.34s", wav->name);
            rebuild_sample_views(true);
        }
    }
    char b[64];
    snprintf(b, sizeof(b), "[%d/%d] %.28s", s_cur_sample + 1, total, s_sample_name);
    set_toast(b);
}

static void handle_ctrl(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    bool pressed = (value > 0.5f);

    switch (id) {
    case CTRL_LOOP_PLAY:
        if (pressed) {
            s_stretch.playing = !s_stretch.playing;
            if (s_stretch.playing) p4_timestretch_seek(&s_stretch, 0.0f, true);
            set_toast(s_stretch.playing ? "WSOLA LOOP PLAYING" : "WSOLA LOOP STOPPED");
        }
        break;
    case CTRL_AUTO_SLICE:
        if (pressed) rebuild_sample_views(true);
        break;
    case CTRL_GRID_16:
        if (pressed) rebuild_sample_views(false);
        break;
    case CTRL_RESAMPLE:
        if (pressed) {
            if (s_resample.state == P4_RESAMP_RECORDING || s_resample.state == P4_RESAMP_ARMED) {
                p4_resample_stop(&s_resample);
            } else {
                p4_resample_start(&s_resample, 0.015f);
                set_toast("RESAMPLE ARMED...");
            }
        }
        break;
    case CTRL_STRETCH:
        s_stretch_norm = value;
        p4_timestretch_set(&s_stretch, 0.5f + value * 1.5f, (s_pitch_norm - 0.5f) * 24.0f);
        p4_loop_fx_set_bpm(&s_loop_fx, 120.0f * (0.5f + value * 1.5f));
        break;
    case CTRL_PITCH:
        s_pitch_norm = value;
        p4_timestretch_set(&s_stretch, 0.5f + s_stretch_norm * 1.5f, (value - 0.5f) * 24.0f);
        break;
    case CTRL_SENS:
        s_sens_norm = value;
        break;
    case CTRL_STUT_8:
    case CTRL_STUT_16:
    case CTRL_STUT_32:
        if (pressed) {
            p4_stutter_div_t target = (id == CTRL_STUT_8) ? P4_STUTTER_1_8 :
                                      ((id == CTRL_STUT_16) ? P4_STUTTER_1_16 : P4_STUTTER_1_32);
            s_stutter_mode = (s_stutter_mode == (uint8_t)target) ? P4_STUTTER_OFF : (uint8_t)target;
            p4_loop_fx_set_stutter(&s_loop_fx, (p4_stutter_div_t)s_stutter_mode);
            set_toast(s_stutter_mode ? "STUTTER ROLL ON!" : "STUTTER OFF");
        }
        break;
    case CTRL_TAPE_STOP:
        if (pressed) {
            s_tape_stop = !s_tape_stop;
            p4_loop_fx_set_tape_stop(&s_loop_fx, s_tape_stop, 380.0f);
            set_toast(s_tape_stop ? "TAPE STOP BRAKE!" : "TAPE SPIN UP");
        }
        break;
    case CTRL_PING_PONG:
        if (pressed) {
            s_ping_pong = !s_ping_pong;
            s_loop_fx.ping_pong = s_ping_pong;
            set_toast(s_ping_pong ? "PING-PONG LOOP ON" : "PING-PONG OFF");
        }
        break;
    case CTRL_EDIT_REV:
        if (pressed) {
            p4_sample_reverse(s_sample_buf, s_sample_len);
            rebuild_sample_views(false);
            set_toast("SAMPLE REVERSED!");
        }
        break;
    case CTRL_EDIT_NORM:
        if (pressed) {
            p4_sample_remove_dc(s_sample_buf, s_sample_len);
            float g = p4_sample_normalize_peak(s_sample_buf, s_sample_len, 0.95f);
            p4_wav_peaks_build(&s_peaks, s_sample_buf, s_sample_len);
            char b[40]; snprintf(b, sizeof(b), "NORMALIZED (%.2fx)", g);
            set_toast(b);
        }
        break;
    case CTRL_EDIT_XFADE:
        if (pressed) {
            p4_sample_crossfade_loop(s_sample_buf, s_sample_len, s_sample_len / 8U, s_sample_len, 2400);
            p4_wav_peaks_build(&s_peaks, s_sample_buf, s_sample_len);
            set_toast("XFADE LOOP STITCHED!");
        }
        break;
    case CTRL_RELOAD:
        if (pressed) select_sample(s_cur_sample);
        break;
    case CTRL_SMP_PREV:
        if (pressed) select_sample(s_cur_sample - 1);
        break;
    case CTRL_SMP_NEXT:
        if (pressed) select_sample(s_cur_sample + 1);
        break;
    case CTRL_VOLUME:
        p4_audio_set_volume((uint8_t)(value * 100.0f));
        break;
    default: break;
    }
}

static void render_audio(float *left, float *right, size_t num_frames,
                         const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *ev = &events[i];
        if (ev->type == P4_EVT_NOTE_ON && ev->value > 0.0f) {
            if (ev->id < s_slicer.num_slices) {
                s_active_slice = (int)ev->id;
                p4_slicer_trigger(&s_slicer, (uint8_t)ev->id, ev->value);
            }
        } else if (ev->type == P4_EVT_NOTE_OFF) {
            if (ev->id < s_slicer.num_slices) {
                p4_slicer_release(&s_slicer, (uint8_t)ev->id);
            }
        }
    }

    static float wsola_buf[P4_AUDIO_MAX_BLOCK_FRAMES];
    if (s_stretch.playing) {
        p4_timestretch_process(&s_stretch, wsola_buf, (uint32_t)num_frames);
        for (size_t i = 0; i < num_frames; i++) {
            left[i]  += wsola_buf[i] * 0.72f;
            right[i] += wsola_buf[i] * 0.72f;
        }
    }

    p4_slicer_render_add(&s_slicer, left, right, (uint32_t)num_frames);
    p4_loop_fx_render_scrub_add(&s_loop_fx, s_sample_buf, s_sample_len, left, right, (uint32_t)num_frames);
    p4_loop_fx_process_bus(&s_loop_fx, left, right, (uint32_t)num_frames);
    p4_resample_push(&s_resample, left, right, (uint32_t)num_frames);
}

/* ---- Native 1280x720 HD Touch UI ---- */
#define C_BG     p4_rgb565(10, 14, 24)
#define C_PANEL  p4_rgb565(18, 26, 44)
#define C_PANEL2 p4_rgb565(26, 38, 64)
#define C_BRD    p4_rgb565(56, 78, 114)
#define C_CYAN   p4_rgb565(56, 189, 248)
#define C_AMBER  p4_rgb565(251, 191, 36)
#define C_GREEN  p4_rgb565(52, 211, 153)
#define C_VIOLET p4_rgb565(167, 139, 250)
#define C_RED    p4_rgb565(244, 63, 94)
#define C_WHITE  p4_rgb565(241, 245, 249)

static void draw_btn(int x, int y, int w, int h, const char *txt, uint16_t bg, uint16_t fg, uint16_t brd)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, brd);
    int tw = (int)strlen(txt) * 12;
    p4_gfx_text(x + (w - tw) / 2, y + (h - 16) / 2, txt, fg, bg, 2);
}

static void draw_slider(int x, int y, int w, int h, const char *lbl, const char *val_s, float v, uint16_t col)
{
    p4_gfx_text(x, y, lbl, C_WHITE, C_BG, 2);
    p4_gfx_text(x + w - (int)strlen(val_s) * 12, y, val_s, col, C_BG, 2);
    p4_gfx_fill_rect(x, y + 22, w, h, C_PANEL);
    int fw = (int)(v * (float)(w - 4));
    if (fw > 0) p4_gfx_fill_rect(x + 2, y + 24, fw, h - 4, col);
    p4_gfx_rect(x, y + 22, w, h, C_BRD);
}

static void on_surface_event(const p4_surface_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;

    switch (ev->type) {
    case P4_SURF_EVT_PAD_DOWN: {
        uint8_t sl = ev->index & 0x0F;
        p4_event_t pe = { .type = P4_EVT_NOTE_ON, .channel = 0, .id = sl, .value = ev->value > 0.05f ? ev->value : 0.9f };
        p4_audio_post_event(&pe);
        p4_surface_set_pad_rgb(sl, 56, 189, 248); /* Highlight hit pad on SMC-PAD / RGB pad controllers */
        break;
    }
    case P4_SURF_EVT_PAD_UP: {
        uint8_t sl = ev->index & 0x0F;
        p4_event_t pe = { .type = P4_EVT_NOTE_OFF, .channel = 0, .id = sl, .value = 0.0f };
        p4_audio_post_event(&pe);
        break;
    }
    case P4_SURF_EVT_KNOB:
        /* 8x 360-deg encoders on M-VAVE SMC-PAD (or any supported controller) */
        switch (ev->index) {
        case 0: p4_ctrl_set_value(CTRL_STRETCH, ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 1: p4_ctrl_set_value(CTRL_PITCH,   ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 2: p4_ctrl_set_value(CTRL_SENS,    ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 3: p4_ctrl_set_value(CTRL_VOLUME,  ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 4: {
            p4_stutter_div_t div = (ev->value < 0.25f) ? P4_STUTTER_OFF :
                                   (ev->value < 0.50f) ? P4_STUTTER_1_8 :
                                   (ev->value < 0.75f) ? P4_STUTTER_1_16 : P4_STUTTER_1_32;
            s_stutter_mode = (uint8_t)div;
            p4_loop_fx_set_stutter(&s_loop_fx, div);
            break;
        }
        default: break;
        }
        break;
    case P4_SURF_EVT_TRANSPORT:
        /* DAW Transport Buttons: 0=PLAY, 1=STOP(TapeStop), 2=REC(Resample), 3=QUANT(AutoSlice), 4=LOOP(PingPong) */
        switch (ev->index) {
        case 0: p4_ctrl_set_value(CTRL_LOOP_PLAY,  1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 1: p4_ctrl_set_value(CTRL_TAPE_STOP,  1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 2: p4_ctrl_set_value(CTRL_RESAMPLE,   1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 3: p4_ctrl_set_value(CTRL_AUTO_SLICE, 1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 4: p4_ctrl_set_value(CTRL_PING_PONG,  1.0f, P4_CTRL_SRC_USB_MIDI); break;
        default: break;
        }
        break;
    case P4_SURF_EVT_BANK:
        if (ev->index == 0) p4_ctrl_set_value(CTRL_SMP_PREV, 1.0f, P4_CTRL_SRC_USB_MIDI);
        else                p4_ctrl_set_value(CTRL_SMP_NEXT, 1.0f, P4_CTRL_SRC_USB_MIDI);
        break;
    }
}

static void on_midi_event(const p4_event_t *evt, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    /* Route through Universal MIDI Surface (M-VAVE SMC-PAD, Akai MPK4, etc.);
     * if unconsumed (e.g. standard piano keyboard), map C2..D#3 (36..51) or 0..15 to slice pads! */
    if (!p4_surface_process_midi(evt)) {
        if (evt->type == P4_EVT_NOTE_ON || evt->type == P4_EVT_NOTE_OFF) {
            p4_event_t mapped = *evt;
            if (mapped.id >= 36) mapped.id = (uint16_t)((mapped.id - 36) & 0x0F);
            p4_audio_post_event(&mapped);
        } else if (evt->type == P4_EVT_CC) {
            p4_controls_handle_midi_cc((uint8_t)evt->id, evt->value);
        }
    }
}

static void render_ui(const p4_audio_stats_t *ast, const p4_usb_midi_status_t *mst)
{
    if (p4_display_width() < 1000) {
        /* Compact 240x240 WebUI Virtual Display */
        p4_gfx_clear(C_BG);
        p4_gfx_text(6, 6, "P4-CHOP SAMPLER", C_CYAN, C_BG, 1);
        uint32_t sl_starts[P4_SLICER_MAX_SLICES];
        for (uint8_t i = 0; i < s_slicer.num_slices; i++) sl_starts[i] = s_slicer.slices[i].start;
        float ph = s_loop_fx.scrub_active ? s_loop_fx.scrub_pos : p4_timestretch_get_pos_norm(&s_stretch);
        p4_ui_rect_t wr = { 6, 22, 228, 86 };
        p4_wav_peaks_draw(&s_peaks, wr, 0.0f, 1.0f, ph, sl_starts, s_slicer.num_slices, s_active_slice, C_CYAN);
        p4_ui_rect_t pr = { 6, 114, 228, 108 };
        p4_ui_draw_pad_grid(pr, 4, 4, s_active_slice, C_AMBER, C_PANEL2);
        p4_gfx_text(6, 226, s_toast, C_AMBER, C_BG, 1);
        return;
    }

    /* Native 1280x720 HD Layout */
    p4_settings_theme_t sth = {
        .synth_title = "P4-CHOP", .bg = C_BG, .panel = C_PANEL, .panel2 = C_PANEL2,
        .border = C_BRD, .accent = C_CYAN, .accent2 = C_AMBER,
        .text = C_WHITE, .text_on_accent = C_BG, .muted = C_GREEN, .danger = C_RED, .on_panic = NULL,
    };
    if (p4_settings_is_open()) { p4_settings_draw(&sth); return; }

    p4_gfx_clear(C_BG);
    p4_gfx_fill_rect(0, 0, 1280, 62, C_PANEL);
    p4_gfx_fill_rect(0, 61, 1280, 2, C_CYAN);
    p4_gfx_text(18, 18, "P4-CHOP", C_CYAN, C_PANEL, 3);

    draw_btn(220, 8, 150, 46, s_stretch.playing ? "STOP LOOP" : "PLAY LOOP",
             s_stretch.playing ? C_GREEN : C_PANEL2, s_stretch.playing ? C_BG : C_WHITE, C_CYAN);
    draw_btn(384, 8, 156, 46, "AUTO SLICE", C_PANEL2, C_AMBER, C_AMBER);
    draw_btn(554, 8, 130, 46, "GRID 16", C_PANEL2, C_WHITE, C_BRD);
    bool r_act = (s_resample.state == P4_RESAMP_RECORDING || s_resample.state == P4_RESAMP_ARMED);
    draw_btn(698, 8, 160, 46, r_act ? "RESAMP REC" : "RESAMPLE",
             r_act ? C_RED : C_PANEL2, C_WHITE, r_act ? C_WHITE : C_RED);

    char stat[40];
    if (mst && mst->connected) {
        snprintf(stat, sizeof(stat), "PAD:%.10s %3.0f%%", p4_surface_active_profile_name(), ast->cpu_load_pct);
    } else {
        snprintf(stat, sizeof(stat), "CPU %4.1f%% XR %lu", ast->cpu_load_pct, (unsigned long)ast->xruns);
    }
    p4_gfx_text(874, 24, stat, mst && mst->connected ? C_AMBER : C_GREEN, C_PANEL, 2);
    p4_settings_draw_button(1164, 8, 96, 46, &sth);

    /* Waveform Display (x=24..1256, y=76..258) — touch-scrubbable! */
    uint32_t sl_starts[P4_SLICER_MAX_SLICES];
    for (uint8_t i = 0; i < s_slicer.num_slices; i++) sl_starts[i] = s_slicer.slices[i].start;
    float ph = (s_loop_fx.scrub_active || s_loop_fx.ping_pong)
               ? s_loop_fx.scrub_pos : p4_timestretch_get_pos_norm(&s_stretch);
    p4_ui_rect_t wr = { 24, 76, 1232, 182 };
    p4_wav_peaks_draw(&s_peaks, wr, 0.0f, 1.0f, ph, sl_starts, s_slicer.num_slices, s_active_slice, C_CYAN);
    char wlbl[104];
    snprintf(wlbl, sizeof(wlbl), "[%d/%d] %s  |  DRAG WAVEFORM TO SCRUB",
             s_cur_sample + 1, total_sample_count(), s_sample_name);
    p4_gfx_text(34, 82, wlbl, C_AMBER, p4_rgb565(12, 16, 26), 1);

    /* Left: 4x4 MPC Slice Pad Grid (x=24..724, y=274..696) */
    {
        const int gx = 24, gy = 274, gw = 700, gh = 422;
        const int cw = gw / 4, ch = gh / 4;
        for (int r = 0; r < 4; r++) {
            for (int c = 0; c < 4; c++) {
                int idx = r * 4 + c;
                int px = gx + c * cw + 3;
                int py = gy + r * ch + 3;
                int pw = cw - 6;
                int ph = ch - 6;
                bool has_slice = (idx < (int)s_slicer.num_slices);
                bool active    = (idx == s_active_slice && has_slice);
                uint16_t bg  = active ? C_CYAN : (has_slice ? ((idx % 4 == 0) ? C_VIOLET : C_PANEL2) : C_PANEL);
                uint16_t fg  = active ? C_BG   : (has_slice ? C_WHITE : C_BRD);
                uint16_t brd = active ? C_WHITE : (has_slice ? C_BRD : p4_rgb565(30, 40, 58));
                p4_gfx_fill_rect(px, py, pw, ph, bg);
                p4_gfx_rect(px, py, pw, ph, brd);
                char plbl[8];
                if (has_slice) snprintf(plbl, sizeof(plbl), "S%02d", idx + 1);
                else           snprintf(plbl, sizeof(plbl), "---");
                int tw = (int)strlen(plbl) * 12;
                p4_gfx_text(px + (pw - tw) / 2, py + (ph - 16) / 2, plbl, fg, bg, 2);
            }
        }
    }

    /* Right: WSOLA Stretch/Pitch Sliders + Performance FX + Sample Edit Buttons (x=748..1256) */
    char vbuf[20];
    snprintf(vbuf, sizeof(vbuf), "%.2fx (%.0fBPM)", 0.5f + s_stretch_norm * 1.5f, 120.0f * (0.5f + s_stretch_norm * 1.5f));
    draw_slider(748, 276, 508, 42, "WSOLA STRETCH", vbuf, s_stretch_norm, C_CYAN);

    snprintf(vbuf, sizeof(vbuf), "%+3d ST", (int)((s_pitch_norm - 0.5f) * 24.0f));
    draw_slider(748, 356, 508, 42, "INDEP PITCH", vbuf, s_pitch_norm, C_VIOLET);

    snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_sens_norm * 100.0f));
    draw_slider(748, 436, 508, 36, "SLICE SENS", vbuf, s_sens_norm, C_AMBER);

    /* Performance FX Row (y=514..574) */
    draw_btn(748,  514, 118, 58, "STUT 1/8", s_stutter_mode == P4_STUTTER_1_8  ? C_CYAN : C_PANEL2, s_stutter_mode == P4_STUTTER_1_8  ? C_BG : C_WHITE, C_BRD);
    draw_btn(878,  514, 118, 58, "STUT 1/16",s_stutter_mode == P4_STUTTER_1_16 ? C_CYAN : C_PANEL2, s_stutter_mode == P4_STUTTER_1_16 ? C_BG : C_WHITE, C_BRD);
    draw_btn(1008, 514, 118, 58, "TAPE STP", s_tape_stop ? C_RED : C_PANEL2, C_WHITE, s_tape_stop ? C_WHITE : C_RED);
    draw_btn(1138, 514, 118, 58, "PNG-PNG",  s_ping_pong ? C_GREEN : C_PANEL2, s_ping_pong ? C_BG : C_WHITE, C_BRD);

    /* Sample Edit Row (y=586..644) */
    draw_btn(748,  586, 118, 56, "REVERSE",  C_PANEL2, C_AMBER, C_BRD);
    draw_btn(878,  586, 118, 56, "NORMALZ",  C_PANEL2, C_GREEN, C_BRD);
    draw_btn(1008, 586, 118, 56, "XFADE LP", C_PANEL2, C_CYAN,  C_BRD);
    draw_btn(1138, 586, 118, 56, "RELOAD",   C_PANEL2, C_WHITE, C_BRD);

    /* Sample Selector & Toast Footer (y=654..696) */
    draw_btn(748,  654, 96, 42, "< SMP", C_PANEL2, C_CYAN, C_CYAN);
    p4_gfx_fill_rect(852, 654, 300, 42, C_PANEL);
    p4_gfx_rect(852, 654, 300, 42, C_BRD);
    char ftxt[48];
    if (s_toast_ticks > 0) {
        snprintf(ftxt, sizeof(ftxt), "%.23s", s_toast);
    } else {
        snprintf(ftxt, sizeof(ftxt), "%d/%d %.18s", s_cur_sample + 1, total_sample_count(), s_sample_name);
    }
    ftxt[23] = '\0';
    p4_gfx_text(862, 667, ftxt, s_toast_ticks > 0 ? C_AMBER : C_WHITE, C_PANEL, 2);
    draw_btn(1160, 654, 96, 42, "SMP >", C_PANEL2, C_CYAN, C_CYAN);
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 1000) return;
    if (p4_settings_handle_touch(ev, NULL)) return;

    /* Waveform touch scrubbing (DOWN / MOVE / UP) */
    if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        p4_loop_fx_set_scrub(&s_loop_fx, false, 0.0f);
        return;
    }
    if (p4_touch_in_rect(ev, 24, 76, 1232, 182)) {
        float norm = (float)(ev->x - 24) / 1232.0f;
        p4_loop_fx_set_scrub(&s_loop_fx, true, norm);
        return;
    }

    if (ev->type == P4_TOUCH_DOWN) {
        /* Top bar buttons */
        if (p4_touch_in_rect(ev, 220, 8, 150, 46)) { p4_ctrl_set_value(CTRL_LOOP_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 384, 8, 156, 46)) { p4_ctrl_set_value(CTRL_AUTO_SLICE, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 554, 8, 130, 46)) { p4_ctrl_set_value(CTRL_GRID_16, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 698, 8, 160, 46)) { p4_ctrl_set_value(CTRL_RESAMPLE, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1164, 8, 96, 46)) { p4_settings_open(); return; }

        /* 4x4 MPC Slice Pads */
        p4_ui_rect_t pr = { 24, 274, 700, 422 };
        int pad = p4_ui_touch_pad_grid(pr, 4, 4, ev->x, ev->y);
        if (pad >= 0) {
            p4_event_t pe = { .type = P4_EVT_NOTE_ON, .channel = 0, .id = (uint16_t)pad, .value = 0.92f };
            p4_audio_post_event(&pe);
            return;
        }

        /* FX & Sample Edit buttons */
        if (p4_touch_in_rect(ev, 748,  514, 118, 58)) { p4_ctrl_set_value(CTRL_STUT_8,    1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 878,  514, 118, 58)) { p4_ctrl_set_value(CTRL_STUT_16,   1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1008, 514, 118, 58)) { p4_ctrl_set_value(CTRL_TAPE_STOP, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1138, 514, 118, 58)) { p4_ctrl_set_value(CTRL_PING_PONG, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 748,  586, 118, 56)) { p4_ctrl_set_value(CTRL_EDIT_REV,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 878,  586, 118, 56)) { p4_ctrl_set_value(CTRL_EDIT_NORM, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1008, 586, 118, 56)) { p4_ctrl_set_value(CTRL_EDIT_XFADE,1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1138, 586, 118, 56)) { p4_ctrl_set_value(CTRL_RELOAD,    1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 748,  654, 96,  42)) { p4_ctrl_set_value(CTRL_SMP_PREV,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 1160, 654, 96,  42)) { p4_ctrl_set_value(CTRL_SMP_NEXT,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
    }

    /* Sliders (respond smoothly on both DOWN and MOVE) */
    if (p4_touch_in_rect(ev, 748, 276, 508, 70)) {
        p4_ctrl_set_value(CTRL_STRETCH, (float)(ev->x - 748) / 508.0f, P4_CTRL_SRC_HARDWARE);
    } else if (p4_touch_in_rect(ev, 748, 356, 508, 70)) {
        p4_ctrl_set_value(CTRL_PITCH, (float)(ev->x - 748) / 508.0f, P4_CTRL_SRC_HARDWARE);
    } else if (p4_touch_in_rect(ev, 748, 436, 508, 66)) {
        p4_ctrl_set_value(CTRL_SENS, (float)(ev->x - 748) / 508.0f, P4_CTRL_SRC_HARDWARE);
    }
}

static void register_controls(void)
{
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_LOOP_PLAY,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Transport", .label = "PLAY LOOP", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_AUTO_SLICE, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Slicer",    .label = "AUTO SLICE",.midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_GRID_16,    .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Slicer",    .label = "GRID 16",   .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_RESAMPLE,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Slicer",    .label = "RESAMPLE",  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_STRETCH,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "WSOLA",     .label = "Stretch",   .def = 0.333f, .midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_PITCH,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "WSOLA",     .label = "Pitch",     .def = 0.50f,  .midi_cc = 71, .midi_note = -1 },
        { .id = CTRL_SENS,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Slicer",    .label = "Sens",      .def = 0.55f,  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_STUT_8,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Loop FX",   .label = "STUT 1/8",  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_STUT_16,    .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Loop FX",   .label = "STUT 1/16", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_STUT_32,    .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Loop FX",   .label = "STUT 1/32", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_TAPE_STOP,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Loop FX",   .label = "TAPE STOP", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_PING_PONG,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Loop FX",   .label = "PING-PONG", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_EDIT_REV,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Edit",      .label = "REVERSE",   .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_EDIT_NORM,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Edit",      .label = "NORMALIZE", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_EDIT_XFADE, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Edit",      .label = "XFADE LP",  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_RELOAD,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Edit",      .label = "RELOAD",    .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_SMP_PREV,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Sample",    .label = "< SMP",     .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_SMP_NEXT,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Sample",    .label = "SMP >",     .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,     .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Master",    .label = "Master",    .def = 0.95f,  .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_register(&ctrls[i]);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-CHOP: Sample Slicer, WSOLA Time-Stretch & Resampling Workstation ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-CHOP",
        .subtitle = "SAMPLE SLICER - WSOLA - RESAMPLER",
        .version = "P4-1 SYNTH LAYER 1 SDK",
        .theme = P4_SPLASH_CHOP,
        .accent_col = p4_rgb565(56, 189, 248),
        .accent2_col = p4_rgb565(251, 191, 36),
        .duration_ms = 1100,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    s_sample_buf = (float *)heap_caps_calloc(CHOP_BUF_FRAMES, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_sample_buf) {
        ESP_LOGE(TAG, "Failed to allocate PSRAM sample buffer");
        return;
    }

    p4_loop_fx_init(&s_loop_fx, (float)CHOP_SR);
    p4_resample_init(&s_resample, (float)CHOP_SR, 2.0f);

    /* Scan all WAVs from /sdcard/samples into PSRAM if an SD card is inserted */
    if (p4_sd_init() == ESP_OK) {
        s_sd_count = p4_sd_scan_wav_dir(P4_SD_MOUNT_POINT "/samples", s_sd_samples, P4_SD_MAX_SAMPLES, 1024 * 1024);
        if (s_sd_count > 0) {
            ESP_LOGI(TAG, "Loaded %d SD sample(s) from /sdcard/samples", s_sd_count);
        }
    }
    /* Start on first SD sample if present, otherwise Factory Loop #1 */
    select_sample(s_sd_count > 0 ? CHOP_NUM_FACTORY : 0);

    ESP_ERROR_CHECK(p4_controls_init("P4-CHOP Sample Workstation", "layer1_chop"));
    register_controls();
    p4_controls_set_callback(handle_ctrl, NULL);
    ESP_ERROR_CHECK(p4_controls_start_hw_scanner());

    p4_audio_config_t audio_cfg = {
        .sample_rate = cfg.sample_rate,
        .block_frames = cfg.block_frames,
        .volume_pct = 95,
        .enable_speaker_pa = true,
        .render_cb = render_audio,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&audio_cfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    /* Optional Universal MIDI Pad Surface (auto-detects M-VAVE SMC-PAD, Akai MPK4, MiniLab 3, Launchkey) */
    ESP_ERROR_CHECK(p4_surface_init(on_surface_event, NULL));
    p4_usb_midi_config_t midi_cfg = P4_USB_MIDI_CONFIG_DEFAULT();
    midi_cfg.forward_to_audio = false; /* Routed through p4_surface_process_midi() with fallback */
    midi_cfg.event_cb = on_midi_event;
    ESP_ERROR_CHECK(p4_usb_midi_start(&midi_cfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    p4_audio_stats_t ast;
    p4_usb_midi_status_t mst;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(33));

        /* When internal resampling completes, swap captured buffer into live workspace & auto-slice! */
        if (s_resample.state == P4_RESAMP_DONE && s_resample.captured_frames > 512U) {
            s_sample_len = (s_resample.captured_frames < CHOP_BUF_FRAMES) ? s_resample.captured_frames : CHOP_BUF_FRAMES;
            memcpy(s_sample_buf, s_resample.buf, s_sample_len * sizeof(float));
            s_resample.state = P4_RESAMP_IDLE;
            s_resamp_count++;
            snprintf(s_sample_name, sizeof(s_sample_name), "RESAMPLED #%lu", (unsigned long)s_resamp_count);
            p4_sample_normalize_peak(s_sample_buf, s_sample_len, 0.92f);
            rebuild_sample_views(true);
            set_toast("RESAMPLED & SLICED!");
        }

        if (s_toast_ticks > 0) s_toast_ticks--;
        p4_audio_get_stats(&ast);
        p4_usb_midi_get_status(&mst);
        render_ui(&ast, &mst);
        p4_display_present();
    }
}
