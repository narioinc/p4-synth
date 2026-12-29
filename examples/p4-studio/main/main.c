/*
 * P4-STUDIO — Layer 1 Advanced DSP Showcase Synthesizer
 *
 * Integrates ALL Layer 1 DSP & Wavetable UI SDK modules simultaneously on ESP32-P4:
 *   1. p4_wavetable.h — 6-voice 5x Stereo Unison Morphing Wavetable + 10 Warp Modes +
 *                       Parametric Wave Sections + 6-Stage Hand-Draw Guardrails + FFT Mipmaps
 *   2. p4_wt_ui.h     — 3D Isometric Cascade, Freehand/Section Wave Editor, FFT Harmonic Painter
 *   3. p4_physmod.h   — Karplus-Strong Plucked String + 16-Mode Modal Resonator
 *   4. p4_spectral.h  — 16-Band Channel Vocoder (ES8311 Line-In) + 64-Band PIE FFT Spectrum
 *   5. p4_fx.h        — ZDF Moog Ladder -> BBD Chorus -> Tape Delay -> Hadamard FDN Reverb -> Comp
 *   6. p4_modmatrix.h — 16-Slot Bipolar Mod Matrix + MPE Voice Allocator
 *   7. p4_looper.h    — 4-Track Beat-Synced Stereo Audio Looper in 32 MB PSRAM
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_splash.h"
#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_storage.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_modmatrix.h"
#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_wt_ui.h"
#include "p4synth/p4_physmod.h"
#include "p4synth/p4_spectral.h"
#include "p4synth/p4_looper.h"
#include "p4synth/p4_midi_perf.h"
#include "p4synth/p4_midi_surface.h"
#include "esp_timer.h"

static const char *TAG = "p4_studio";

#define STUDIO_VOICES 6
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

enum {
    ENG_WAVETABLE = 0,
    ENG_KARPLUS,
    ENG_MODAL,
    ENG_VOCODER,
};

enum {
    VIEW_3D_WT = 0,
    VIEW_DRAW_WT,
    VIEW_HARM_WT,
    VIEW_FFT_SPEC,
};

enum {
    MOD_DST_CUTOFF = 0,
    MOD_DST_MORPH  = 1,
};

enum {
    CTRL_ENGINE = 0,
    CTRL_MORPH,
    CTRL_WARP,
    CTRL_CUTOFF,
    CTRL_RESO,
    CTRL_CHORUS,
    CTRL_DELAY,
    CTRL_REVERB,
    CTRL_LFO_RATE,
    CTRL_LFO_DEPTH,
    CTRL_LOOP_REC,
    CTRL_LOOP_UNDO,
    CTRL_LOOP_REV,
    CTRL_LOOP_CLR,
    CTRL_GAIN,
    CTRL_VOLUME,
    CTRL_WT_WARP_MODE,
    CTRL_WT_UNISON,
};

static p4_mpe_alloc_t          s_mpe;
static p4_mod_matrix_t         s_mod;
static p4_wt_editable_t        s_wt_ed;
static p4_wt_voice_t           s_wt_voice[STUDIO_VOICES];
static p4_karplus_t            s_ks[STUDIO_VOICES];
static p4_modal_bank_t         s_modal;
static p4_vocoder_t            s_vocoder;
static p4_spectrum_t           s_spectrum;
static p4_moog_ladder_t        s_moog_l, s_moog_r;
static p4_chorus_t             s_chorus;
static p4_tape_delay_t         s_delay;
static p4_fdn_reverb_t         s_reverb;
static p4_compressor_t         s_comp;
static p4_looper_t             s_looper;
static p4_midi_perf_t          s_perf;

/* Ready-to-use Layer 1 Wavetable UI widgets */
static p4_ui_wt_3d_view_t      s_ui_3d;
static p4_ui_wt_wave_editor_t  s_ui_ed;
static p4_ui_wt_harmonics_t    s_ui_harm;
static int                     s_view_mode = VIEW_3D_WT;
static uint8_t                 s_preset_cycle = 0;

static float s_env[STUDIO_VOICES];
static float s_modal_exc = 0.0f;
static float s_lfo_phase = 0.0f;

static volatile int   s_engine    = ENG_WAVETABLE;
static volatile float s_morph     = 0.35f;
static volatile float s_warp      = 0.25f;
static volatile int   s_warp_mode = P4_WT_WARP_SYNC_WIN;
static volatile int   s_unison    = 3; /* 1..5 stereo unison voices */
static volatile float s_cutoff    = 0.72f;
static volatile float s_reso      = 0.30f;
static volatile float s_chorus_mx = 0.30f;
static volatile float s_delay_mx  = 0.25f;
static volatile float s_rev_mx    = 0.32f;
static volatile float s_lfo_rate  = 0.25f;
static volatile float s_lfo_depth = 0.20f;
static volatile bool  s_loop_rev  = false;

static void IRAM_ATTR studio_render(float *out_l, float *out_r, size_t nframes,
                                    const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    static uint32_t rng = 0x13572468u;
    for (size_t e = 0; e < num_events; e++) {
        int vi = p4_mpe_handle_event(&s_mpe, &events[e]);
        if (events[e].type == P4_EVT_NOTE_ON && vi >= 0) {
            float f = p4_mpe_voice_freq_hz(&s_mpe, (uint8_t)vi);
            rng = rng * 1664525u + 1013904223u;
            p4_wt_voice_note_on(&s_wt_voice[vi], f, rng);
            p4_ks_pluck(&s_ks[vi], f, events[e].value, 0.25f + s_morph * 0.65f, 0.55f + s_warp * 0.42f);
            p4_modal_tune(&s_modal, f, s_warp, 0.3f + s_morph * 0.65f, 0.72f);
            s_modal_exc = events[e].value * 0.85f;
        }
    }

    /* Update LFO1 & 16-slot Modulation Matrix once per 1.33 ms block */
    float lfo_hz = 0.1f + s_lfo_rate * 8.0f;
    s_lfo_phase += (2.0f * (float)M_PI * lfo_hz * (float)nframes) / 48000.0f;
    if (s_lfo_phase >= 2.0f * (float)M_PI) s_lfo_phase -= 2.0f * (float)M_PI;
    p4_mod_set_source(&s_mod, P4_MOD_SRC_LFO1, sinf(s_lfo_phase));
    p4_mod_set_slot(&s_mod, 0, P4_MOD_SRC_LFO1, MOD_DST_CUTOFF, s_lfo_depth * 0.45f);
    p4_mod_set_slot(&s_mod, 1, P4_MOD_SRC_TOUCH_X, MOD_DST_MORPH, 0.5f);
    p4_mod_set_slot(&s_mod, 2, P4_MOD_SRC_TOUCH_Y, MOD_DST_CUTOFF, 0.5f);
    p4_mod_process(&s_mod);

    /* Smooth parameter updates (~10 ms 1-pole) + musical guardrails */
    static float sm_cut = 0.72f, sm_reso = 0.25f, sm_morph = 0.35f, sm_warp = 0.25f;
    float tgt_cut   = p4_mod_get_dest(&s_mod, MOD_DST_CUTOFF, s_cutoff);
    float tgt_morph = p4_mod_get_dest(&s_mod, MOD_DST_MORPH, s_morph);
    sm_cut   += 0.14f * (tgt_cut - sm_cut);
    sm_reso  += 0.12f * (s_reso * 0.75f - sm_reso);
    sm_morph += 0.14f * (tgt_morph - sm_morph);
    sm_warp  += 0.14f * (s_warp - sm_warp);

    float cut_hz = 140.0f * powf(82.0f, sm_cut);
    p4_moog_set(&s_moog_l, cut_hz, sm_reso, 1.05f);
    p4_moog_set(&s_moog_r, cut_hz, sm_reso, 1.05f);
    p4_chorus_set(&s_chorus, 0.55f, 2.8f, s_chorus_mx * 0.75f);
    p4_tape_delay_set(&s_delay, 360.0f, 0.44f, s_delay_mx * 0.65f, 0.22f);
    p4_fdn_reverb_set(&s_reverb, 0.76f, 0.38f, s_rev_mx * 0.70f);

    const int eng = s_engine;
    static DRAM_ATTR float car_buf[P4_AUDIO_MAX_BLOCK_FRAMES];
    static DRAM_ATTR float voc_out[P4_AUDIO_MAX_BLOCK_FRAMES];
    static DRAM_ATTR float vl_buf[P4_AUDIO_MAX_BLOCK_FRAMES];
    static DRAM_ATTR float vr_buf[P4_AUDIO_MAX_BLOCK_FRAMES];

    int active_cnt = 0;
    for (int v = 0; v < STUDIO_VOICES; v++) {
        if (s_mpe.voices[v].active) active_cnt++;
    }
    float voice_scale = (active_cnt > 1) ? (0.50f / sqrtf((float)active_cnt)) : 0.50f;

    memset(out_l, 0, nframes * sizeof(float));
    memset(out_r, 0, nframes * sizeof(float));

    if (eng == ENG_WAVETABLE || eng == ENG_VOCODER) {
        uint8_t u_cnt = (uint8_t)((s_unison < 1) ? 1 : (s_unison > 5 ? 5 : s_unison));
        p4_wt_warp_mode_t wm = (p4_wt_warp_mode_t)(s_warp_mode % P4_WT_WARP_COUNT);
        for (int v = 0; v < STUDIO_VOICES; v++) {
            p4_mpe_voice_t *mv = &s_mpe.voices[v];
            if (!mv->active) continue;
            p4_wt_voice_t *wv = &s_wt_voice[v];
            wv->morph     = sm_morph;
            wv->warp      = sm_warp * 2.0f - 1.0f;
            wv->warp_mode = wm;
            wv->sub_shape = P4_WT_SUB_SINE;
            wv->sub_level = 0.20f;
            p4_wt_voice_set_unison(wv, u_cnt, 16.0f, P4_WT_DETUNE_SUPER, 0.80f, 0.85f);

            float f = p4_mpe_voice_freq_hz(&s_mpe, (uint8_t)v);
            p4_wt_voice_process_block(wv, f, NULL, vl_buf, vr_buf, nframes, false);

            for (size_t i = 0; i < nframes; i++) {
                if (mv->gate) {
                    s_env[v] += 0.008f;
                    if (s_env[v] > 1.0f) s_env[v] = 1.0f;
                } else {
                    s_env[v] *= 0.9985f;
                    if (s_env[v] < 0.0005f) { mv->active = false; s_env[v] = 0.0f; break; }
                }
                float g = s_env[v] * mv->velocity * voice_scale;
                out_l[i] += vl_buf[i] * g;
                out_r[i] += vr_buf[i] * g;
            }
        }
        for (size_t i = 0; i < nframes; i++) {
            car_buf[i] = 0.5f * (out_l[i] + out_r[i]);
            out_l[i] = p4_moog_process(&s_moog_l, out_l[i]);
            out_r[i] = p4_moog_process(&s_moog_r, out_r[i]);
        }
    } else if (eng == ENG_KARPLUS) {
        for (size_t i = 0; i < nframes; i++) {
            float m = 0.0f;
            for (int v = 0; v < STUDIO_VOICES; v++) m += p4_ks_process(&s_ks[v]) * 0.35f;
            out_l[i] = p4_moog_process(&s_moog_l, m);
            out_r[i] = p4_moog_process(&s_moog_r, m);
        }
    } else {
        for (size_t i = 0; i < nframes; i++) {
            float exc = s_modal_exc;
            s_modal_exc *= 0.82f;
            float s = p4_modal_process(&s_modal, exc) * 0.45f;
            out_l[i] = p4_moog_process(&s_moog_l, s);
            out_r[i] = p4_moog_process(&s_moog_r, s);
        }
    }

    if (eng == ENG_VOCODER) {
        const float *mod_in = p4_audio_in_left();
        float mod_pk = 0.0f;
        for (size_t i = 0; i < nframes; i++) {
            float a = fabsf(mod_in[i]);
            if (a > mod_pk) mod_pk = a;
        }
        p4_vocoder_process_block(&s_vocoder, mod_in, car_buf, voc_out, nframes);
        float dry_bleed = (mod_pk < 0.002f) ? 0.45f : 0.0f;
        for (size_t i = 0; i < nframes; i++) {
            out_l[i] = voc_out[i] + out_l[i] * dry_bleed;
            out_r[i] = voc_out[i] + out_r[i] * dry_bleed;
        }
    }

    p4_chorus_process_block(&s_chorus, out_l, out_r, nframes);
    p4_tape_delay_process_block(&s_delay, out_l, out_r, nframes);
    p4_fdn_reverb_process_block(&s_reverb, out_l, out_r, nframes);
    p4_looper_process_block(&s_looper, out_l, out_r, out_l, out_r, nframes);
    p4_comp_process_block(&s_comp, out_l, out_r, nframes);

    p4_spectrum_push_block(&s_spectrum, out_l, nframes);
}

static void on_ctrl(uint16_t id, float v, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    if (src != P4_CTRL_SRC_INTERNAL) {
        p4_perf_record_ctrl(&s_perf, id, v);
    }
    switch (id) {
        case CTRL_ENGINE:       s_engine = ((int)(v * 3.99f)) & 3; break;
        case CTRL_MORPH:        s_morph = v; break;
        case CTRL_WARP:         s_warp = v; break;
        case CTRL_WT_WARP_MODE: s_warp_mode = (int)(v * (float)(P4_WT_WARP_COUNT - 1) + 0.5f); break;
        case CTRL_WT_UNISON:    s_unison = 1 + (int)(v * 4.0f + 0.5f); break;
        case CTRL_CUTOFF:       s_cutoff = v; break;
        case CTRL_RESO:         s_reso = v; break;
        case CTRL_CHORUS:       s_chorus_mx = v; break;
        case CTRL_DELAY:        s_delay_mx = v; break;
        case CTRL_REVERB:       s_rev_mx = v; break;
        case CTRL_LFO_RATE:     s_lfo_rate = v; break;
        case CTRL_LFO_DEPTH:    s_lfo_depth = v; break;
        case CTRL_LOOP_REC:
            if (v > 0.5f) {
                p4_looper_rec_toggle(&s_looper, 0);
                p4_ctrl_set_led(CTRL_LOOP_REC,
                                (s_looper.tracks[0].state == P4_LOOP_RECORDING ||
                                 s_looper.tracks[0].state == P4_LOOP_OVERDUBBING) ? 255 : 0);
            }
            break;
        case CTRL_LOOP_UNDO: if (v > 0.5f) p4_looper_undo(&s_looper, 0); break;
        case CTRL_LOOP_REV:
            s_loop_rev = (v > 0.5f);
            p4_looper_set_fx(&s_looper, 0, s_loop_rev, false, 0.85f);
            p4_ctrl_set_led(CTRL_LOOP_REV, s_loop_rev ? 255 : 0);
            break;
        case CTRL_LOOP_CLR:
            if (v > 0.5f) {
                p4_looper_clear(&s_looper, 0);
                p4_ctrl_set_led(CTRL_LOOP_REC, 0);
            }
            break;
        case CTRL_GAIN:   p4_audio_set_gain(1.00f + v * 3.50f); break;
        case CTRL_VOLUME: p4_audio_set_volume((uint8_t)(v * 100.0f)); break;
        default: break;
    }
}

static int s_studio_drag_idx = -1;
static const uint16_t k_studio_slider_ids[4] = { CTRL_MORPH, CTRL_CUTOFF, CTRL_RESO, CTRL_REVERB };

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;

    if (p4_display_width() >= 1000) {
        if (p4_settings_handle_touch(ev, NULL)) return;
        static const uint16_t hd_sl_ids[8] = {
            CTRL_MORPH, CTRL_WARP, CTRL_CUTOFF, CTRL_RESO,
            CTRL_CHORUS, CTRL_DELAY, CTRL_REVERB, CTRL_VOLUME
        };
        if (ev->type == P4_TOUCH_DOWN) {
            s_studio_drag_idx = -1;
            /* Top bar: 4 Engine buttons + SET */
            for (int e = 0; e < 4; e++) {
                if (p4_touch_in_rect(ev, 250 + e * 210, 8, 198, 46)) {
                    p4_ctrl_set_value(CTRL_ENGINE, (float)e / 3.0f, P4_CTRL_SRC_HARDWARE);
                    return;
                }
            }
            if (p4_touch_in_rect(ev, 1110, 8, 146, 46)) { p4_settings_open(); return; }

            /* Viewport Mode Tabs (y=72..106, x=24..770) */
            for (int t = 0; t < 4; t++) {
                if (p4_touch_in_rect(ev, 24 + t * 140, 72, 134, 34)) {
                    s_view_mode = t;
                    return;
                }
            }
            /* Quick Warp-Mode & Unison pills on top-right of viewport tab bar */
            if (p4_touch_in_rect(ev, 586, 72, 102, 34)) {
                int next_wm = (s_warp_mode + 1) % P4_WT_WARP_COUNT;
                p4_ctrl_set_value(CTRL_WT_WARP_MODE, (float)next_wm / (float)(P4_WT_WARP_COUNT - 1), P4_CTRL_SRC_HARDWARE);
                return;
            }
            if (p4_touch_in_rect(ev, 694, 72, 76, 34)) {
                int next_u = (s_unison % 5) + 1;
                p4_ctrl_set_value(CTRL_WT_UNISON, (float)(next_u - 1) / 4.0f, P4_CTRL_SRC_HARDWARE);
                return;
            }

            /* Wave-Lab Tool Row (y=396..430) when in DRAW/SEC or HARMONICS view */
            if (s_view_mode == VIEW_DRAW_WT || s_view_mode == VIEW_HARM_WT) {
                if (p4_touch_in_rect(ev, 24, 396, 120, 34)) {
                    s_ui_ed.mode = (s_ui_ed.mode == P4_WT_EDIT_FREEHAND) ? P4_WT_EDIT_SECTIONS : P4_WT_EDIT_FREEHAND;
                    return;
                }
                if (p4_touch_in_rect(ev, 150, 396, 120, 34)) {
                    p4_wt_guard_preset_t next_g = (p4_wt_guard_preset_t)(((int)s_wt_ed.guard_preset + 1) % 3);
                    p4_wt_editable_set_guard_preset(&s_wt_ed, next_g);
                    return;
                }
                if (p4_touch_in_rect(ev, 276, 396, 118, 34)) {
                    if (s_ui_ed.mode == P4_WT_EDIT_SECTIONS) p4_ui_wt_editor_cycle_sec_type(&s_ui_ed, &s_wt_ed);
                    else {
                        s_preset_cycle = (uint8_t)((s_preset_cycle + 1u) % P4_WT_PRESET_COUNT);
                        p4_wt_editable_load_preset(&s_wt_ed, s_wt_ed.selected_frame, (p4_wt_section_preset_t)s_preset_cycle);
                    }
                    return;
                }
                if (p4_touch_in_rect(ev, 400, 396, 118, 34)) {
                    if (s_ui_ed.mode == P4_WT_EDIT_SECTIONS) p4_ui_wt_editor_split_section(&s_ui_ed, &s_wt_ed);
                    else p4_wt_editable_morph_fill(&s_wt_ed, 0, s_wt_ed.bank.num_frames - 1u, true);
                    return;
                }
                if (p4_touch_in_rect(ev, 524, 396, 120, 34)) {
                    p4_wt_editable_morph_fill(&s_wt_ed, 0, s_wt_ed.bank.num_frames - 1u, true);
                    return;
                }
                if (p4_touch_in_rect(ev, 650, 396, 120, 34)) {
                    static uint8_t b_idx = 0;
                    b_idx = (uint8_t)((b_idx + 1u) & 3u);
                    p4_wt_editable_load_factory_bank(&s_wt_ed, b_idx);
                    return;
                }
            } else {
                /* Keyframe Filmstrip (y=396..430) in 3D view */
                p4_ui_rect_t film = { 24, 396, 746, 34 };
                if (p4_ui_wt_touch_filmstrip(film, &s_wt_ed, ev) >= 0) {
                    float m = (float)s_wt_ed.selected_frame / (float)(s_wt_ed.bank.num_frames - 1u);
                    p4_ctrl_set_value(CTRL_MORPH, m, P4_CTRL_SRC_HARDWARE);
                    return;
                }
            }

            /* Bottom-Left Looper Row (y=444..550) */
            if (p4_touch_in_rect(ev, 24,  444, 176, 106)) { p4_ctrl_set_value(CTRL_LOOP_REC, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 214, 444, 176, 106)) { p4_ctrl_set_value(CTRL_LOOP_UNDO, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 404, 444, 176, 106)) { p4_ctrl_set_value(CTRL_LOOP_REV, s_loop_rev ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 594, 444, 176, 106)) { p4_ctrl_set_value(CTRL_LOOP_CLR, 1.0f, P4_CTRL_SRC_HARDWARE); return; }

            /* Bottom-Left Performance Row (y=568..696): SCALE, CHORD, ARP */
            if (p4_touch_in_rect(ev, 24, 568, 238, 128)) {
                static const p4_scale_type_t scales[4] = { P4_SCALE_CHROMATIC, P4_SCALE_MINOR, P4_SCALE_PENT_MINOR, P4_SCALE_DORIAN };
                static int si = 0; si = (si + 1) & 3;
                p4_perf_set_scale(&s_perf, scales[si], 0);
                return;
            }
            if (p4_touch_in_rect(ev, 278, 568, 238, 128)) {
                static const p4_chord_type_t chords[4] = { P4_CHORD_OFF, P4_CHORD_MINOR, P4_CHORD_MIN7, P4_CHORD_MAJ7 };
                static int ci = 0; ci = (ci + 1) & 3;
                p4_perf_set_chord(&s_perf, chords[ci]);
                return;
            }
            if (p4_touch_in_rect(ev, 532, 568, 238, 128)) {
                static int ai = 0; ai = (ai + 1) % 3;
                p4_perf_set_arp(&s_perf, ai == 0 ? P4_ARP_OFF : (ai == 1 ? P4_ARP_UP : P4_ARP_UPDOWN), ai != 0, 2);
                return;
            }
            /* Right 8 Touch Sliders (x=796..1256, y=76 + i*77) */
            if (ev->x >= 796 && ev->x <= 1256 && ev->y >= 76 && ev->y <= 692) {
                int idx = (ev->y - 76) / 77;
                if (idx >= 0 && idx < 8) {
                    s_studio_drag_idx = idx;
                    p4_ctrl_set_value(hd_sl_ids[idx], p4_touch_slider_norm(ev->x, 796, 460), P4_CTRL_SRC_HARDWARE);
                    return;
                }
            }
        }

        /* Interactive Viewport Dispatch (y=112..390) */
        if (s_studio_drag_idx >= 0 && s_studio_drag_idx < 8) {
            if (ev->type == P4_TOUCH_MOVE) {
                p4_ctrl_set_value(hd_sl_ids[s_studio_drag_idx], p4_touch_slider_norm(ev->x, 796, 460), P4_CTRL_SRC_HARDWARE);
            } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
                s_studio_drag_idx = -1;
            }
            return;
        }

        if (s_view_mode == VIEW_3D_WT) {
            if (p4_ui_wt_3d_touch(&s_ui_3d, ev)) {
                p4_ctrl_set_value(CTRL_MORPH, s_ui_3d.morph, P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(CTRL_WARP, (s_ui_3d.warp + 1.0f) * 0.5f, P4_CTRL_SRC_HARDWARE);
            }
        } else if (s_view_mode == VIEW_DRAW_WT) {
            p4_ui_wt_editor_touch(&s_ui_ed, &s_wt_ed, ev);
        } else if (s_view_mode == VIEW_HARM_WT) {
            p4_ui_wt_harmonics_touch(&s_ui_harm, &s_wt_ed, ev);
        } else {
            if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
                if (p4_touch_in_rect(ev, 24, 112, 746, 278)) {
                    p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_X, ((float)(ev->x - 24) / 746.0f) * 2.0f - 1.0f);
                    p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_Y, (1.0f - (float)(ev->y - 112) / 278.0f) * 2.0f - 1.0f);
                }
            } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_X, 0.0f);
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_Y, 0.0f);
            }
        }
        return;
    }

    /* Compact 240x240 WebUI Touch Handling */
    if (ev->type == P4_TOUCH_DOWN) {
        s_studio_drag_idx = -1;
        for (int i = 0; i < 4; i++) {
            int ry = 126 + i * 20;
            if (ev->y >= ry && ev->y < ry + 20) {
                s_studio_drag_idx = i;
                p4_ctrl_set_value(k_studio_slider_ids[i], p4_touch_slider_norm(ev->x, 52, 180), P4_CTRL_SRC_HARDWARE);
                return;
            }
        }
        if (ev->y >= 28 && ev->y < 126) {
            if (s_view_mode == VIEW_DRAW_WT) {
                p4_ui_wt_editor_touch(&s_ui_ed, &s_wt_ed, ev);
            } else {
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_X, ((float)ev->x / 239.0f) * 2.0f - 1.0f);
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_Y, (1.0f - (float)(ev->y - 28) / 98.0f) * 2.0f - 1.0f);
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE) {
        if (s_studio_drag_idx >= 0 && s_studio_drag_idx < 4) {
            p4_ctrl_set_value(k_studio_slider_ids[s_studio_drag_idx], p4_touch_slider_norm(ev->x, 52, 180), P4_CTRL_SRC_HARDWARE);
        } else if (ev->y >= 28 && ev->y < 126) {
            if (s_view_mode == VIEW_DRAW_WT) p4_ui_wt_editor_touch(&s_ui_ed, &s_wt_ed, ev);
            else {
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_X, ((float)ev->x / 239.0f) * 2.0f - 1.0f);
                p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_Y, (1.0f - (float)(ev->y - 28) / 98.0f) * 2.0f - 1.0f);
            }
        }
    } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        s_studio_drag_idx = -1;
        p4_ui_wt_editor_touch(&s_ui_ed, &s_wt_ed, ev);
        p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_X, 0.0f);
        p4_mod_set_source(&s_mod, P4_MOD_SRC_TOUCH_Y, 0.0f);
    } else if (ev->type == P4_TOUCH_TAP && ev->y < 28) {
        if (ev->x > 160) s_view_mode = (s_view_mode + 1) & 3;
        else {
            int next = (s_engine + 1) & 3;
            p4_ctrl_set_value(CTRL_ENGINE, (float)next / 3.0f, P4_CTRL_SRC_HARDWARE);
        }
    }
}

static void sync_mpk4_pad_leds(void)
{
    for (uint8_t i = 0; i < 4; i++) {
        if ((int)i == s_engine) p4_surface_set_pad_rgb(i, 56, 189, 248);
        else                    p4_surface_set_pad_rgb(i, 12, 20, 32);
    }
    p4_surface_set_pad_rgb(4, s_perf.scale ? 52 : 12, s_perf.scale ? 211 : 20, s_perf.scale ? 153 : 32);
    p4_surface_set_pad_rgb(5, s_perf.chord ? 167 : 12, s_perf.chord ? 139 : 20, s_perf.chord ? 250 : 32);
    p4_surface_set_pad_rgb(6, s_perf.arp_mode ? 251 : 12, s_perf.arp_mode ? 191 : 20, s_perf.arp_mode ? 36 : 32);
    bool lrec = (s_looper.tracks[0].state == P4_LOOP_RECORDING || s_looper.tracks[0].state == P4_LOOP_OVERDUBBING);
    p4_surface_set_pad_rgb(7, lrec ? 255 : 20, lrec ? 30 : 20, lrec ? 60 : 20);
}

static void on_surface_event(const p4_surface_event_t *sev, void *ctx)
{
    (void)ctx;
    static const uint16_t knob_map[8] = {
        CTRL_MORPH, CTRL_WARP, CTRL_CUTOFF, CTRL_RESO,
        CTRL_CHORUS, CTRL_DELAY, CTRL_REVERB, CTRL_GAIN
    };
    if (sev->type == P4_SURF_EVT_KNOB && sev->index < 8) {
        uint16_t cid = knob_map[sev->index];
        float val = sev->is_relative ? (p4_ctrl_get_value(cid) + sev->value) : sev->value;
        if (val < 0.0f) val = 0.0f;
        if (val > 1.0f) val = 1.0f;
        p4_ctrl_set_value(cid, val, P4_CTRL_SRC_USB_MIDI);
    } else if (sev->type == P4_SURF_EVT_PAD_DOWN) {
        uint8_t pad = sev->index & 7u;
        if (pad < 4) p4_ctrl_set_value(CTRL_ENGINE, (float)pad / 3.0f, P4_CTRL_SRC_USB_MIDI);
        else if (pad == 4) {
            static const p4_scale_type_t scales[4] = { P4_SCALE_CHROMATIC, P4_SCALE_MINOR, P4_SCALE_PENT_MINOR, P4_SCALE_DORIAN };
            static int si = 0; si = (si + 1) & 3;
            p4_perf_set_scale(&s_perf, scales[si], 0);
        } else if (pad == 5) {
            static const p4_chord_type_t chords[4] = { P4_CHORD_OFF, P4_CHORD_MINOR, P4_CHORD_MIN7, P4_CHORD_MAJ7 };
            static int ci = 0; ci = (ci + 1) & 3;
            p4_perf_set_chord(&s_perf, chords[ci]);
        } else if (pad == 6) {
            static int ai = 0; ai = (ai + 1) % 3;
            p4_perf_set_arp(&s_perf, ai == 0 ? P4_ARP_OFF : (ai == 1 ? P4_ARP_UP : P4_ARP_UPDOWN), ai != 0, 2);
        } else if (pad == 7) {
            p4_ctrl_set_value(CTRL_LOOP_REC, 1.0f, P4_CTRL_SRC_USB_MIDI);
        }
        sync_mpk4_pad_leds();
    } else if (sev->type == P4_SURF_EVT_TRANSPORT) {
        if (sev->index == 2) p4_ctrl_set_value(CTRL_LOOP_REC, 1.0f, P4_CTRL_SRC_USB_MIDI);
        else if (sev->index == 1) p4_ctrl_set_value(CTRL_LOOP_CLR, 1.0f, P4_CTRL_SRC_USB_MIDI);
        else if (sev->index == 3) { s_perf.auto_rec = !s_perf.auto_rec; s_perf.auto_play = true; }
        else if (sev->index == 4) p4_ctrl_set_value(CTRL_LOOP_REV, s_loop_rev ? 0.0f : 1.0f, P4_CTRL_SRC_USB_MIDI);
    }
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    if (p4_surface_process_midi(ev)) return;
    if (ev->type == P4_EVT_NOTE_ON || ev->type == P4_EVT_NOTE_OFF) {
        p4_perf_handle_note(&s_perf, ev->type == P4_EVT_NOTE_ON, ev->channel, (uint8_t)ev->id, ev->value);
    } else if (ev->type == P4_EVT_CC) {
        p4_controls_handle_midi_cc((uint8_t)ev->id, ev->value);
    } else {
        p4_audio_post_event(ev);
    }
}

static void draw_hd_btn(int x, int y, int w, int h, const char *txt, uint16_t bg, uint16_t fg, uint16_t brd, int scale)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, brd);
    int tw = (int)strlen(txt) * 6 * scale;
    int th = 8 * scale;
    p4_gfx_text(x + (w - tw) / 2, y + (h - th) / 2, txt, fg, bg, scale);
}

static void draw_ui(void)
{
    static const char *eng_names[4]  = { "WAVETABLE", "KARPLUS", "MODAL-16", "VOCODER" };
    static const char *view_names[4] = { "3D WAVE", "DRAW/SEC", "HARMONICS", "64-FFT" };
    static const char *lp_names[5]   = { "EMPTY", "REC", "PLAY", "OVERDUB", "MUTE" };
    uint16_t bg     = p4_rgb565(6, 10, 20);
    uint16_t hdr    = p4_rgb565(16, 24, 44);
    uint16_t pan2   = p4_rgb565(26, 38, 64);
    uint16_t brd    = p4_rgb565(46, 68, 108);
    uint16_t cyan   = p4_rgb565(56, 189, 248);
    uint16_t green  = p4_rgb565(52, 211, 153);
    uint16_t violet = p4_rgb565(167, 139, 250);
    uint16_t amber  = p4_rgb565(251, 191, 36);
    uint16_t red    = p4_rgb565(244, 63, 94);
    uint16_t white  = p4_rgb565(241, 245, 249);

    if (p4_display_width() >= 1000) {
        p4_settings_theme_t sth = {
            .synth_title = "P4-STUDIO", .bg = bg, .panel = hdr, .panel2 = pan2,
            .border = brd, .accent = cyan, .accent2 = green,
            .text = white, .text_on_accent = bg, .muted = amber, .danger = red, .on_panic = NULL,
        };
        if (p4_settings_is_open()) { p4_settings_draw(&sth); return; }

        p4_gfx_clear(bg);
        p4_gfx_fill_rect(0, 0, 1280, 62, hdr);
        p4_gfx_fill_rect(0, 61, 1280, 2, green);
        p4_gfx_text(18, 18, "P4-STUDIO", cyan, hdr, 3);

        for (int e = 0; e < 4; e++) {
            bool act = ((s_engine & 3) == e);
            draw_hd_btn(250 + e * 210, 8, 198, 46, eng_names[e],
                        act ? amber : pan2, act ? bg : white, act ? white : brd, 2);
        }
        p4_settings_draw_button(1110, 8, 146, 46, &sth);

        /* Viewport Mode Tabs + Warp Mode & Unison pills (y=72..106) */
        for (int t = 0; t < 4; t++) {
            bool act = (s_view_mode == t);
            draw_hd_btn(24 + t * 140, 72, 134, 34, view_names[t],
                        act ? cyan : pan2, act ? bg : white, act ? white : brd, 2);
        }
        char utxt[12];
        snprintf(utxt, sizeof(utxt), "UNI:%d", s_unison);
        draw_hd_btn(586, 72, 102, 34, p4_wt_warp_name((p4_wt_warp_mode_t)s_warp_mode), pan2, violet, violet, 1);
        draw_hd_btn(694, 72, 76,  34, utxt, pan2, green, green, 1);

        /* Main Interactive Viewport (x=24, y=112, w=746, h=278) */
        p4_spectrum_compute(&s_spectrum);
        s_ui_3d.morph     = s_morph;
        s_ui_3d.warp      = s_warp * 2.0f - 1.0f;
        s_ui_3d.warp_mode = (p4_wt_warp_mode_t)(s_warp_mode % P4_WT_WARP_COUNT);

        if (s_view_mode == VIEW_3D_WT) {
            p4_ui_wt_3d_draw(&s_ui_3d, &s_wt_ed.bank);
        } else if (s_view_mode == VIEW_DRAW_WT) {
            p4_ui_wt_editor_draw(&s_ui_ed, &s_wt_ed);
        } else if (s_view_mode == VIEW_HARM_WT) {
            p4_ui_wt_harmonics_draw(&s_ui_harm, &s_wt_ed);
        } else {
            p4_spectrum_draw(&s_spectrum, 24, 112, 746, 278, green, hdr);
            p4_gfx_rect(24, 112, 746, 278, brd);
            p4_gfx_text(38, 120, "64-BAND PIE FFT SPECTRUM  (DRAG XY: MORPH x CUTOFF)", amber, hdr, 2);
        }

        /* Filmstrip or Wave-Lab Tool Row (y=396..430) */
        if (s_view_mode == VIEW_DRAW_WT || s_view_mode == VIEW_HARM_WT) {
            char gtxt[20];
            snprintf(gtxt, sizeof(gtxt), "GRD:%s", p4_wt_guard_name(s_wt_ed.guard_preset));
            draw_hd_btn(24,  396, 120, 34, s_ui_ed.mode == P4_WT_EDIT_SECTIONS ? "MODE:SEC" : "MODE:DRAW",
                        s_ui_ed.mode == P4_WT_EDIT_SECTIONS ? violet : cyan, bg, white, 1);
            draw_hd_btn(150, 396, 120, 34, gtxt, pan2, green, green, 1);
            draw_hd_btn(276, 396, 118, 34, s_ui_ed.mode == P4_WT_EDIT_SECTIONS ? "SEC TYPE" : "SHAPE +", pan2, amber, brd, 1);
            draw_hd_btn(400, 396, 118, 34, s_ui_ed.mode == P4_WT_EDIT_SECTIONS ? "SPLIT SEC" : "SPEC FILL", pan2, white, brd, 1);
            draw_hd_btn(524, 396, 120, 34, "SPEC MORPH", pan2, cyan, cyan, 1);
            draw_hd_btn(650, 396, 120, 34, "BANK NEXT", pan2, violet, brd, 1);
        } else {
            p4_ui_rect_t film = { 24, 396, 746, 34 };
            p4_ui_wt_draw_filmstrip(film, &s_wt_ed, s_morph, NULL);
        }

        /* Bottom-Left Row 1: PSRAM Looper Controls (y=444..550) */
        uint8_t lst = s_looper.tracks[0].state % 5;
        bool lrec = (lst == P4_LOOP_RECORDING || lst == P4_LOOP_OVERDUBBING);
        char ltxt[20];
        snprintf(ltxt, sizeof(ltxt), "LP:%s", lp_names[lst]);
        draw_hd_btn(24,  444, 176, 106, ltxt, lrec ? red : (lst == P4_LOOP_PLAYING ? green : pan2),
                    lrec ? white : (lst == P4_LOOP_PLAYING ? bg : white), lrec ? white : red, 2);
        draw_hd_btn(214, 444, 176, 106, "UNDO", pan2, amber, brd, 2);
        bool lrev = s_loop_rev;
        draw_hd_btn(404, 444, 176, 106, lrev ? "REV: ON" : "REV: OFF", lrev ? cyan : pan2, lrev ? bg : white, brd, 2);
        draw_hd_btn(594, 444, 176, 106, "CLEAR", pan2, white, brd, 2);

        /* Bottom-Left Row 2: Scale / Chord / Arp Performance Engine (y=568..696) */
        static const char *sc_n[4] = { "SCALE:CHRM", "SCALE:MIN", "SCALE:PENT", "SCALE:DOR" };
        static const char *ch_n[4] = { "CHORD:OFF",  "CHORD:MIN", "CHORD:MIN7", "CHORD:MAJ7" };
        static const char *ar_n[3] = { "ARP:OFF",    "ARP:UP",    "ARP:UP-DN" };
        draw_hd_btn(24,  568, 238, 128, sc_n[s_perf.scale & 3], s_perf.scale ? green : pan2, s_perf.scale ? bg : white, brd, 2);
        draw_hd_btn(278, 568, 238, 128, ch_n[s_perf.chord & 3], s_perf.chord ? violet : pan2, s_perf.chord ? bg : white, brd, 2);
        draw_hd_btn(532, 568, 238, 128, ar_n[s_perf.arp_mode % 3], s_perf.arp_mode ? amber : pan2, s_perf.arp_mode ? bg : white, brd, 2);

        /* Right: 8 Full FX & Synth Touch Sliders */
        static const uint16_t hd_sl_ids[8] = {
            CTRL_MORPH, CTRL_WARP, CTRL_CUTOFF, CTRL_RESO,
            CTRL_CHORUS, CTRL_DELAY, CTRL_REVERB, CTRL_VOLUME
        };
        static const char *hd_lbls[8] = { "WT MORPH", "WT WARP", "MOOG CUTOFF", "MOOG RESO", "BBD CHORUS", "TAPE DELAY", "FDN REVERB", "MASTER VOL" };
        const uint16_t hd_cols[8] = { amber, violet, cyan, red, cyan, amber, green, green };
        for (int i = 0; i < 8; i++) {
            int sy = 76 + i * 77;
            float val = p4_ctrl_get_value(hd_sl_ids[i]);
            if (val < 0.0f) val = 0.0f;
            if (val > 1.0f) val = 1.0f;
            char vs[16];
            snprintf(vs, sizeof(vs), "%3d%%", (int)(val * 100.0f));
            p4_gfx_text(796, sy, hd_lbls[i], white, bg, 2);
            p4_gfx_text(1256 - (int)strlen(vs) * 12, sy, vs, hd_cols[i], bg, 2);
            p4_gfx_fill_rect(796, sy + 22, 460, 42, hdr);
            int fw = (int)(val * 456.0f);
            if (fw > 0) p4_gfx_fill_rect(798, sy + 24, fw, 38, hd_cols[i]);
            p4_gfx_rect(796, sy + 22, 460, 42, brd);
        }
        return;
    }

    /* Compact 240x240 WebUI Virtual Display */
    p4_gfx_fill_rect(0, 0, 240, 26, hdr);
    p4_gfx_text(6, 9, "P4-STUDIO", cyan, hdr, 1);
    p4_gfx_text(86, 9, eng_names[s_engine & 3], amber, hdr, 1);
    p4_gfx_text(170, 9, view_names[s_view_mode & 3], green, hdr, 1);

    p4_spectrum_compute(&s_spectrum);
    if (s_view_mode == VIEW_3D_WT) {
        s_ui_3d.morph = s_morph;
        s_ui_3d.warp  = s_warp * 2.0f - 1.0f;
        s_ui_3d.warp_mode = (p4_wt_warp_mode_t)(s_warp_mode % P4_WT_WARP_COUNT);
        p4_ui_wt_3d_draw(&s_ui_3d, &s_wt_ed.bank);
    } else if (s_view_mode == VIEW_DRAW_WT) {
        p4_ui_wt_editor_draw(&s_ui_ed, &s_wt_ed);
    } else if (s_view_mode == VIEW_HARM_WT) {
        p4_ui_wt_harmonics_draw(&s_ui_harm, &s_wt_ed);
    } else {
        p4_spectrum_draw(&s_spectrum, 4, 30, 232, 92, green, bg);
        p4_gfx_rect(4, 30, 232, 92, p4_rgb565(30, 41, 59));
    }

    static const char *sl_lbls[4] = { "MORPH", "CUTOF", "RESO", "REV" };
    const uint16_t sl_cols[4] = { amber, cyan, red, green };
    uint16_t border = p4_rgb565(38, 56, 88);
    p4_gfx_fill_rect(0, 124, 240, 86, bg);
    for (int i = 0; i < 4; i++) {
        int ry = 128 + i * 20;
        float val = p4_ctrl_get_value(k_studio_slider_ids[i]);
        if (val < 0.0f) val = 0.0f;
        if (val > 1.0f) val = 1.0f;
        p4_gfx_text(6, ry + 3, sl_lbls[i], white, bg, 1);
        p4_gfx_fill_rect(52, ry, 180, 14, hdr);
        int fw = (int)(val * 178.0f);
        if (fw > 0) p4_gfx_fill_rect(53, ry + 1, fw, 12, sl_cols[i]);
        p4_gfx_rect(52, ry, 180, 14, border);
    }

    p4_gfx_fill_rect(0, 210, 240, 30, hdr);
    char foot[44];
    snprintf(foot, sizeof(foot), "LP:%s U:%d %s",
             lp_names[s_looper.tracks[0].state % 5], s_unison,
             p4_wt_warp_name((p4_wt_warp_mode_t)s_warp_mode));
    p4_gfx_text(6, 220, foot, white, hdr, 1);
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-STUDIO Advanced Wavetable & Layer 1 DSP Showcase ===");
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));
    p4_splash_config_t splash = {
        .title = "P4-STUDIO",
        .subtitle = "WT LAB + 4-ENGINE DSP",
        .version = "P4-1 LAYER 1 SDK",
        .theme = P4_SPLASH_STUDIO,
        .accent_col = p4_rgb565(52, 211, 153),
        .accent2_col = p4_rgb565(56, 189, 248),
        .duration_ms = 900,
    };
    p4_splash_show(&splash);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    p4_sd_init();
    p4_mpe_init(&s_mpe, STUDIO_VOICES, 12.0f);
    p4_mod_init(&s_mod);
    p4_wt_editable_init(&s_wt_ed, 16);
    for (int v = 0; v < STUDIO_VOICES; v++) {
        p4_wt_voice_init(&s_wt_voice[v], &s_wt_ed.bank, 48000.0f);
        p4_ks_init(&s_ks[v], 48000.0f);
    }
    p4_modal_init(&s_modal, 48000.0f);
    p4_vocoder_init(&s_vocoder, 48000.0f);
    p4_spectrum_init(&s_spectrum);
    p4_moog_init(&s_moog_l, 48000.0f);
    p4_moog_init(&s_moog_r, 48000.0f);
    p4_chorus_init(&s_chorus, 48000.0f);
    p4_tape_delay_init(&s_delay, 48000.0f, 1500);
    p4_fdn_reverb_init(&s_reverb, 48000.0f);
    p4_comp_init(&s_comp, 48000.0f);
    p4_looper_init(&s_looper, 48000, 6);
    p4_perf_init(&s_perf, 120.0f, NULL, NULL);
    p4_perf_set_bpm(&s_perf, 120.0f, false);
    p4_surface_init(on_surface_event, NULL);
    p4_surface_load_map();

    /* Configure Wavetable UI widgets for native 1280x720 or compact 240x240 */
    p4_ui_rect_t vp = (p4_display_width() >= 1000)
        ? (p4_ui_rect_t){ 24, 112, 746, 278 }
        : (p4_ui_rect_t){ 4, 30, 232, 92 };
    p4_ui_wt_3d_init(&s_ui_3d, vp);
    p4_ui_wt_editor_init(&s_ui_ed, vp);
    p4_ui_wt_harmonics_init(&s_ui_harm, vp, (p4_display_width() >= 1000) ? 32 : 16);

    ESP_ERROR_CHECK(p4_controls_init("P4-STUDIO (WT Lab + Layer 1 DSP)", "layer1_studio"));
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_ENGINE,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Synth",  .label = "Engine",    .def = 0.00f, .midi_cc = 70, .midi_note = -1 },
        { .id = CTRL_MORPH,        .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Synth",  .label = "Morph",     .def = 0.35f, .midi_cc = 1,  .midi_note = -1 },
        { .id = CTRL_WARP,         .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Synth",  .label = "Warp",      .def = 0.25f, .midi_cc = 75, .midi_note = -1 },
        { .id = CTRL_WT_WARP_MODE, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Synth",  .label = "Warp Mode", .def = 0.60f, .midi_cc = 76, .midi_note = -1 },
        { .id = CTRL_WT_UNISON,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Synth",  .label = "Unison",    .def = 0.50f, .midi_cc = 77, .midi_note = -1 },
        { .id = CTRL_CUTOFF,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Moog",   .label = "Cutoff",    .def = 0.72f, .midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_RESO,         .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Moog",   .label = "Reso",      .def = 0.30f, .midi_cc = 71, .midi_note = -1 },
        { .id = CTRL_CHORUS,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX Rack",.label = "Chorus",    .def = 0.30f, .midi_cc = 93, .midi_note = -1 },
        { .id = CTRL_DELAY,        .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX Rack",.label = "Tape Dly",  .def = 0.25f, .midi_cc = 94, .midi_note = -1 },
        { .id = CTRL_REVERB,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX Rack",.label = "FDN Rev",   .def = 0.32f, .midi_cc = 91, .midi_note = -1 },
        { .id = CTRL_LFO_RATE,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",    .label = "LFO Rate",  .def = 0.25f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LFO_DEPTH,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",    .label = "LFO Amt",   .def = 0.20f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LOOP_REC,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Looper", .label = "LOOP REC",  .def = 0.0f,  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LOOP_UNDO,    .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Looper", .label = "UNDO",      .def = 0.0f,  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LOOP_REV,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "Looper", .label = "REV",       .def = 0.0f,  .toggle = true, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_LOOP_CLR,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Looper", .label = "CLEAR",     .def = 0.0f,  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_GAIN,         .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Master", .label = "Gain",      .def = 0.46f, .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,       .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Master", .label = "Master",    .def = 0.95f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) p4_ctrl_register(&ctrls[i]);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = {
        .sample_rate = 48000,
        .block_frames = 64,
        .volume_pct = 95,
        .enable_speaker_pa = true,
        .enable_audio_in = true,
        .render_cb = studio_render,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    p4_audio_set_gain(2.60f);
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.forward_to_audio = false;
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    uint32_t ui_div = 0;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(4));
        p4_perf_tick(&s_perf, (uint64_t)esp_timer_get_time());
        if ((++ui_div % 9u) == 0u) {
            draw_ui();
            p4_display_present();
        }
    }
}
