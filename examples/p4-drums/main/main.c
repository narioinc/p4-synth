/**
 * @file main.c
 * @brief P4-DRUMS — 16-Voice Drum Machine & 16-Step Sequencer (Layer 1 SDK).
 *
 * Features:
 *   - 16 zero-sample analog/FM drum voices (808/909 Kicks, Snare, Clap, Rim, Snap,
 *     Closed/Pedal/Open Hi-Hats w/ choke, Low/Mid/High Toms, Cowbell, Clave, Shaker, Crash)
 *   - 16-track x 16-step pattern sequencer with 4 switchable patterns (A/B/C/D),
 *     per-step velocity/accent, BPM (60..200), Swing (0..60%), and live pad overdub REC
 *   - Plug-and-play USB-MIDI drum pad support via p4_midi_surface (M-VAVE SMC-PAD,
 *     Akai MPK Mini Mk4, Arturia MiniLab 3, Novation Launchkey, plus generic Akai/GM pads
 *     on Notes 36..51) with RGB pad feedback and 8-knob live parameter control
 *   - Native 1280x720 HD touchscreen UI + 240x240 WebUI virtual display + Global SET menu
 */

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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
#include "drums16_dsp.h"

static const char *TAG = "p4_drums";

#define DRUMS_SR       48000U
#define NUM_PATTERNS   4
#define NUM_STEPS      16

/* Layer 1 Control IDs */
enum {
    CTRL_PLAY      = 500,
    CTRL_STOP      = 501,
    CTRL_REC       = 502,
    CTRL_PAT_NEXT  = 503,
    CTRL_PAT_PREV  = 504,
    CTRL_MUTE_SEL  = 505,
    CTRL_CLR_TRK   = 506,
    CTRL_CLR_PAT   = 507,
    CTRL_RESET_FAC = 508,
    CTRL_VEL_CURVE = 509, /* Cycle Velocity Curve: LIN/SOFT/HARD/S-CRV/FULL */
    CTRL_KIT_PREV  = 518, /* Previous Drum Kit Patch (1..8) */
    CTRL_KIT_NEXT  = 519, /* Next Drum Kit Patch (1..8) */

    CTRL_TUNE      = 510, /* Selected drum Tune  (0..1) */
    CTRL_DECAY     = 511, /* Selected drum Decay (0..1) */
    CTRL_TONE      = 512, /* Selected drum Tone  (0..1) */
    CTRL_LEVEL     = 513, /* Selected drum Level (0..1) */
    CTRL_BPM       = 514, /* 0..1 -> 60..200 BPM */
    CTRL_SWING     = 515, /* 0..1 -> 0..60% */
    CTRL_DRIVE     = 516, /* 0..1 -> Master Punch/Drive */
    CTRL_VEL_DEPTH = 517, /* 0..1 -> Velocity Tracking Sensitivity */
    CTRL_VOLUME    = 114, /* Master Volume */
};

/* Core 1 Audio Engine & Sequencer State */
static drums16_kit_t     s_kit;
/* patterns[pat][drum][step] = velocity 0 (off) or 1..127 (on) */
static uint8_t           s_patterns[NUM_PATTERNS][DRUMS16_COUNT][NUM_STEPS];
static volatile uint8_t  s_cur_pat      = 0;
static volatile uint8_t  s_sel_drum     = 0;
static volatile uint8_t  s_ui_page      = 0;      /* 0 = PADS (Live), 1 = SEQ (16-Step Sequencer) */
static volatile bool     s_ui_dirty     = true;
static volatile bool     s_playing      = false;
static volatile bool     s_recording    = false;
static volatile uint8_t  s_cur_step     = 0;
static volatile float    s_bpm          = 120.0f;
static volatile float    s_swing        = 0.0f;   /* 0..0.60 */
static volatile float    s_drive        = 0.28f;
static double            s_step_accum   = 0.0;

static volatile uint16_t s_pad_flash_mask = 0;    /* Bitmask for RGB pad feedback sync */
static char              s_toast[44]      = "P4-DRUMS READY";
static int               s_toast_ticks    = 45;

static void set_toast(const char *msg)
{
    snprintf(s_toast, sizeof(s_toast), "%.43s", msg);
    s_toast_ticks = 45;
    s_ui_dirty = true;
}

static void sync_controls_to_selected_drum(void)
{
    uint8_t d = s_sel_drum;
    if (d >= DRUMS16_COUNT) return;
    p4_ctrl_set_value(CTRL_TUNE,  s_kit.voices[d].tune,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_DECAY, s_kit.voices[d].decay, P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_TONE,  s_kit.voices[d].tone,  P4_CTRL_SRC_INTERNAL);
    p4_ctrl_set_value(CTRL_LEVEL, s_kit.voices[d].level, P4_CTRL_SRC_INTERNAL);
}

static void set_step_mask(uint8_t pat, uint8_t drum, const char *mask, uint8_t vel, uint8_t acc_vel)
{
    for (int s = 0; s < NUM_STEPS && mask[s]; s++) {
        if (mask[s] == 'X')      s_patterns[pat][drum][s] = acc_vel;
        else if (mask[s] == 'x') s_patterns[pat][drum][s] = vel;
        else                     s_patterns[pat][drum][s] = 0;
    }
}

static void load_factory_patterns(void)
{
    memset(s_patterns, 0, sizeof(s_patterns));

    /* Pattern A: Classic 808 Electro / Hip-Hop */
    set_step_mask(0, DRUM16_BD808,   "X.....x...X.....", 96, 127);
    set_step_mask(0, DRUM16_SNARE,   "....X.......X...", 105, 125);
    set_step_mask(0, DRUM16_CLAP,    "....x.......X..x", 85, 118);
    set_step_mask(0, DRUM16_CHH,     "x.x.x.x.x.x.x.xx", 78, 105);
    set_step_mask(0, DRUM16_OHH,     "......x.......x.", 92, 110);
    set_step_mask(0, DRUM16_COWBELL, "..x....x..x.....", 76, 100);

    /* Pattern B: 909 House / Techno */
    set_step_mask(1, DRUM16_BD909,   "X...X...X...X...", 110, 127);
    set_step_mask(1, DRUM16_CLAP,    "....X.......X...", 100, 124);
    set_step_mask(1, DRUM16_CHH,     "x.x.x.x.x.x.x.x.", 75, 100);
    set_step_mask(1, DRUM16_OHH,     "..X...X...X...X.", 95, 118);
    set_step_mask(1, DRUM16_RIM,     "...x..x....x....", 84, 105);
    set_step_mask(1, DRUM16_SHAKER,  "xxxxxxxxxxxxxxxx", 58, 80);
    set_step_mask(1, DRUM16_CRASH,   "X...............", 90, 115);

    /* Pattern C: Breakbeat / Syncopated Toms */
    set_step_mask(2, DRUM16_BD909,   "X.....x...x.....", 102, 127);
    set_step_mask(2, DRUM16_BD808,   "X.........x.....", 92, 118);
    set_step_mask(2, DRUM16_SNARE,   "....X..x.x..X..x", 80, 127);
    set_step_mask(2, DRUM16_SNAP,    "....x.......x...", 85, 110);
    set_step_mask(2, DRUM16_CHH,     "x.xxx.x.x.xxx.x.", 74, 100);
    set_step_mask(2, DRUM16_PEDHH,   "..x.......x.....", 82, 100);
    set_step_mask(2, DRUM16_HTOM,    ".............x..", 96, 115);
    set_step_mask(2, DRUM16_MTOM,    "..............x.", 96, 115);
    set_step_mask(2, DRUM16_LTOM,    "...............X", 100, 122);

    /* Pattern D: Afro / Latin Percussive Groove */
    set_step_mask(3, DRUM16_BD808,   "X..x..x...x..x..", 94, 122);
    set_step_mask(3, DRUM16_CLAVE,   "X..X..X...X.X...", 98, 120);
    set_step_mask(3, DRUM16_COWBELL, "x...x.x.x...x.x.", 82, 105);
    set_step_mask(3, DRUM16_SHAKER,  "x.xxx.xxx.xxx.xx", 68, 92);
    set_step_mask(3, DRUM16_LTOM,    "....x.......x...", 92, 115);
    set_step_mask(3, DRUM16_MTOM,    "..x.......x.....", 90, 112);
    set_step_mask(3, DRUM16_HTOM,    "......x.......x.", 90, 112);
    set_step_mask(3, DRUM16_RIM,     "....X.......X...", 94, 115);
}

static void trigger_pad_from_ui_or_midi(uint8_t pad, float vel01)
{
    if (pad >= DRUMS16_COUNT) return;
    s_sel_drum = pad;
    float v = (vel01 > 0.0f) ? vel01 : 0.92f;

    /* Live quantized overdub recording into current step when REC + PLAY */
    if (s_recording && s_playing) {
        uint8_t v7 = (uint8_t)(v * 127.0f + 0.5f);
        if (v7 < 12) v7 = 12;
        s_patterns[s_cur_pat][pad][s_cur_step] = v7;
    }

    p4_event_t pe = { .type = P4_EVT_NOTE_ON, .channel = 9, .id = pad, .value = v };
    p4_audio_post_event(&pe);
    s_pad_flash_mask |= (uint16_t)(1U << pad);
    s_ui_dirty = true;
    sync_controls_to_selected_drum();
}

static void handle_ctrl(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)ctx;
    bool pressed = (value > 0.5f);
    uint8_t d = s_sel_drum;
    s_ui_dirty = true;

    switch (id) {
    case CTRL_PLAY:
        if (pressed) {
            s_playing = !s_playing;
            if (s_playing) {
                s_step_accum = 0.0;
                set_toast("SEQUENCER PLAYING");
            } else {
                set_toast("SEQUENCER PAUSED");
            }
        }
        break;
    case CTRL_STOP:
        if (pressed) {
            s_playing = false;
            s_recording = false;
            s_cur_step = 0;
            s_step_accum = 0.0;
            set_toast("STOPPED (STEP 1)");
        }
        break;
    case CTRL_REC:
        if (pressed) {
            s_recording = !s_recording;
            if (s_recording && !s_playing) {
                s_playing = true;
                s_step_accum = 0.0;
            }
            set_toast(s_recording ? "LIVE PAD OVERDUB REC!" : "REC OFF");
        }
        break;
    case CTRL_PAT_NEXT:
        if (pressed) {
            s_cur_pat = (uint8_t)((s_cur_pat + 1U) % NUM_PATTERNS);
            char b[32]; snprintf(b, sizeof(b), "PATTERN %c", 'A' + s_cur_pat);
            set_toast(b);
        }
        break;
    case CTRL_PAT_PREV:
        if (pressed) {
            s_cur_pat = (uint8_t)((s_cur_pat + NUM_PATTERNS - 1U) % NUM_PATTERNS);
            char b[32]; snprintf(b, sizeof(b), "PATTERN %c", 'A' + s_cur_pat);
            set_toast(b);
        }
        break;
    case CTRL_MUTE_SEL:
        if (pressed && d < DRUMS16_COUNT) {
            s_kit.voices[d].muted = !s_kit.voices[d].muted;
            char b[36];
            snprintf(b, sizeof(b), "%s %s", drums16_get_info(d)->short_name,
                     s_kit.voices[d].muted ? "MUTED" : "UNMUTED");
            set_toast(b);
        }
        break;
    case CTRL_CLR_TRK:
        if (pressed && d < DRUMS16_COUNT) {
            memset(s_patterns[s_cur_pat][d], 0, NUM_STEPS);
            char b[36];
            snprintf(b, sizeof(b), "CLEARED %s", drums16_get_info(d)->short_name);
            set_toast(b);
        }
        break;
    case CTRL_CLR_PAT:
        if (pressed) {
            memset(s_patterns[s_cur_pat], 0, sizeof(s_patterns[s_cur_pat]));
            char b[36];
            snprintf(b, sizeof(b), "CLEARED PATTERN %c", 'A' + s_cur_pat);
            set_toast(b);
        }
        break;
    case CTRL_RESET_FAC:
        if (pressed) {
            load_factory_patterns();
            for (uint8_t i = 0; i < DRUMS16_COUNT; i++) {
                drums16_reset_voice_defaults(&s_kit, i);
                s_kit.voices[i].muted = false;
            }
            sync_controls_to_selected_drum();
            set_toast("FACTORY KITS & GROOVES RESTORED");
        }
        break;
    case CTRL_TUNE:
        if (d < DRUMS16_COUNT && src != P4_CTRL_SRC_INTERNAL) s_kit.voices[d].tune = value;
        break;
    case CTRL_DECAY:
        if (d < DRUMS16_COUNT && src != P4_CTRL_SRC_INTERNAL) s_kit.voices[d].decay = value;
        break;
    case CTRL_TONE:
        if (d < DRUMS16_COUNT && src != P4_CTRL_SRC_INTERNAL) s_kit.voices[d].tone = value;
        break;
    case CTRL_LEVEL:
        if (d < DRUMS16_COUNT && src != P4_CTRL_SRC_INTERNAL) s_kit.voices[d].level = value;
        break;
    case CTRL_BPM:
        s_bpm = 60.0f + value * 140.0f;
        break;
    case CTRL_SWING:
        s_swing = value * 0.60f;
        break;
    case CTRL_KIT_PREV:
        if (pressed) {
            uint8_t next = (uint8_t)((s_kit.kit_idx + DRUMS16_NUM_KITS - 1U) % DRUMS16_NUM_KITS);
            drums16_load_kit(&s_kit, next);
            s_drive = s_kit.drive;
            p4_ctrl_set_value(CTRL_DRIVE, s_drive, P4_CTRL_SRC_INTERNAL);
            sync_controls_to_selected_drum();
            char b[40];
            snprintf(b, sizeof(b), "KIT %u/8: %s", (unsigned)(next + 1), drums16_get_kit_name(next));
            set_toast(b);
        }
        break;
    case CTRL_KIT_NEXT:
        if (pressed) {
            uint8_t next = (uint8_t)((s_kit.kit_idx + 1U) % DRUMS16_NUM_KITS);
            drums16_load_kit(&s_kit, next);
            s_drive = s_kit.drive;
            p4_ctrl_set_value(CTRL_DRIVE, s_drive, P4_CTRL_SRC_INTERNAL);
            sync_controls_to_selected_drum();
            char b[40];
            snprintf(b, sizeof(b), "KIT %u/8: %s", (unsigned)(next + 1), drums16_get_kit_name(next));
            set_toast(b);
        }
        break;
    case CTRL_VEL_CURVE:
        if (pressed) {
            s_kit.vel_track.curve = (p4_vel_curve_t)(((int)s_kit.vel_track.curve + 1) % P4_VEL_CURVE_COUNT);
            char b[36];
            snprintf(b, sizeof(b), "VEL CURVE: %s", p4_vel_curve_name(s_kit.vel_track.curve));
            set_toast(b);
        }
        break;
    case CTRL_VEL_DEPTH:
        s_kit.vel_track.depth = value;
        break;
    case CTRL_DRIVE:
        s_drive = value;
        s_kit.drive = value;
        break;
    case CTRL_VOLUME:
        p4_audio_set_volume((uint8_t)(value * 100.0f));
        break;
    default:
        break;
    }
}

/* ---- Core 1 Hard-Real-Time Audio + Sample-Accurate Step Clock ---- */
static void trigger_step_voices(uint8_t pat, uint8_t step)
{
    for (uint8_t d = 0; d < DRUMS16_COUNT; d++) {
        uint8_t v7 = s_patterns[pat][d][step];
        if (v7 > 0) {
            drums16_trigger(&s_kit, d, (float)v7 / 127.0f);
            s_pad_flash_mask |= (uint16_t)(1U << d);
        }
    }
}

static void render_audio(float *left, float *right, size_t num_frames,
                         const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;

    /* 1. Process incoming USB/Touch pad hits immediately */
    for (size_t i = 0; i < num_events; i++) {
        const p4_event_t *ev = &events[i];
        if (ev->type == P4_EVT_NOTE_ON && ev->value > 0.0f && ev->id < DRUMS16_COUNT) {
            drums16_trigger(&s_kit, (uint8_t)ev->id, ev->value);
        }
    }

    /* 2. Sample-accurate 16th-note step sequencer clock with Swing */
    if (s_playing) {
        double base_step_samples = ((double)DRUMS_SR * 60.0) / ((double)s_bpm * 4.0);
        size_t offset = 0;
        while (offset < num_frames) {
            if (s_step_accum <= 0.0) {
                uint8_t step = s_cur_step;
                trigger_step_voices(s_cur_pat, step);
                /* Even steps lengthened by swing, odd steps shortened equally */
                double sw = (double)s_swing * 0.5;
                double dur = base_step_samples * ((step & 1U) == 0U ? (1.0 + sw) : (1.0 - sw));
                if (dur < 512.0) dur = 512.0;
                s_step_accum += dur;
            }

            size_t rem = num_frames - offset;
            size_t to_next = (s_step_accum < (double)rem) ? (size_t)ceil(s_step_accum) : rem;
            if (to_next == 0) to_next = 1;
            if (to_next > rem) to_next = rem;

            drums16_process_block(&s_kit, left + offset, right + offset, to_next);
            s_step_accum -= (double)to_next;
            offset += to_next;

            if (s_step_accum <= 0.0) {
                s_cur_step = (uint8_t)((s_cur_step + 1U) & 0x0FU);
            }
        }
    } else {
        drums16_process_block(&s_kit, left, right, num_frames);
    }
}

/* ---- USB-MIDI Drum Pad Surface (M-VAVE SMC-PAD, Akai MPK/MPD, Generic GM) ---- */
static void on_surface_event(const p4_surface_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;

    switch (ev->type) {
    case P4_SURF_EVT_PAD_DOWN: {
        uint8_t pad = ev->index & 0x0F;
        trigger_pad_from_ui_or_midi(pad, ev->value);
        uint8_t br = (uint8_t)(40.0f + p4_vel_clamp01(ev->value) * 215.0f);
        p4_surface_set_pad_rgb(pad, br, (uint8_t)((br * 3U) / 4U), (uint8_t)(br / 7U));
        break;
    }
    case P4_SURF_EVT_PAD_UP:
        break;
    case P4_SURF_EVT_KNOB:
        switch (ev->index) {
        case 0: p4_ctrl_set_value(CTRL_TUNE,   ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 1: p4_ctrl_set_value(CTRL_DECAY,  ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 2: p4_ctrl_set_value(CTRL_TONE,   ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 3: p4_ctrl_set_value(CTRL_LEVEL,  ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 4: p4_ctrl_set_value(CTRL_BPM,    ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 5: p4_ctrl_set_value(CTRL_SWING,  ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 6: p4_ctrl_set_value(CTRL_DRIVE,  ev->value, P4_CTRL_SRC_USB_MIDI); break;
        case 7: p4_ctrl_set_value(CTRL_VOLUME, ev->value, P4_CTRL_SRC_USB_MIDI); break;
        default: break;
        }
        break;
    case P4_SURF_EVT_TRANSPORT:
        switch (ev->index) {
        case 0: p4_ctrl_set_value(CTRL_PLAY,     1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 1: p4_ctrl_set_value(CTRL_STOP,     1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 2: p4_ctrl_set_value(CTRL_REC,      1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 3: p4_ctrl_set_value(CTRL_CLR_TRK,  1.0f, P4_CTRL_SRC_USB_MIDI); break;
        case 4: p4_ctrl_set_value(CTRL_PAT_NEXT, 1.0f, P4_CTRL_SRC_USB_MIDI); break;
        default: break;
        }
        break;
    case P4_SURF_EVT_BANK:
        if (ev->index == 0) p4_ctrl_set_value(CTRL_PAT_PREV, 1.0f, P4_CTRL_SRC_USB_MIDI);
        else                p4_ctrl_set_value(CTRL_PAT_NEXT, 1.0f, P4_CTRL_SRC_USB_MIDI);
        break;
    }
}

static void on_midi_event(const p4_event_t *evt, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    /* Route through built-in VID:PID profiles (M-VAVE SMC-PAD, Akai MPK Mini Mk4, etc.) */
    if (!p4_surface_process_midi(evt)) {
        /* Fallback for generic Akai MPD218 / MPK Mk2/Mk3 / GM drum pads & keyboards */
        if (evt->type == P4_EVT_NOTE_ON && evt->value > 0.0f) {
            uint8_t pad = (evt->id >= 36) ? (uint8_t)((evt->id - 36U) & 0x0FU)
                                          : (uint8_t)(evt->id & 0x0FU);
            trigger_pad_from_ui_or_midi(pad, evt->value);
        } else if (evt->type == P4_EVT_CC) {
            p4_controls_handle_midi_cc((uint8_t)evt->id, evt->value);
        }
    }
}

/* ---- UI Color Palette ---- */
#define C_BG      p4_rgb565(10, 12, 20)
#define C_PANEL   p4_rgb565(18, 24, 38)
#define C_PANEL2  p4_rgb565(28, 36, 58)
#define C_BRD     p4_rgb565(58, 76, 110)
#define C_AMBER   p4_rgb565(251, 191, 36)
#define C_ORANGE  p4_rgb565(249, 115, 22)
#define C_CYAN    p4_rgb565(56, 189, 248)
#define C_GREEN   p4_rgb565(52, 211, 153)
#define C_VIOLET  p4_rgb565(167, 139, 250)
#define C_RED     p4_rgb565(244, 63, 94)
#define C_WHITE   p4_rgb565(241, 245, 249)
#define C_MUTED   p4_rgb565(100, 116, 139)

static uint16_t pad_accent_color(uint8_t pad)
{
    if (pad < 4)  return C_ORANGE; /* Kicks / Snare / Clap */
    if (pad < 9)  return C_CYAN;   /* Rim / Snap / Hats */
    if (pad < 12) return C_VIOLET; /* Toms */
    return C_GREEN;                /* Perc / Crash */
}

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
    p4_gfx_fill_rect(x, y + 20, w, h, C_PANEL);
    int fw = (int)(v * (float)(w - 4));
    if (fw < 0) fw = 0;
    if (fw > w - 4) fw = w - 4;
    if (fw > 0) p4_gfx_fill_rect(x + 2, y + 22, fw, h - 4, col);
    p4_gfx_rect(x, y + 20, w, h, C_BRD);
}

static void render_ui(const p4_audio_stats_t *ast, const p4_usb_midi_status_t *mst)
{
    uint8_t sel = s_sel_drum;
    uint8_t pat = s_cur_pat;

    if (p4_display_width() < 1000) {
        /* Compact 240x240 WebUI Virtual Display */
        p4_gfx_clear(C_BG);
        char hdr[36];
        snprintf(hdr, sizeof(hdr), "P4-DRUMS %c %3dBPM %s",
                 'A' + pat, (int)(s_bpm + 0.5f),
                 s_recording ? "REC" : (s_playing ? "PLY" : "STP"));
        p4_gfx_text(4, 4, hdr, s_recording ? C_RED : C_AMBER, C_BG, 1);

        /* 4x4 Pad Activity Grid (y=18..178) */
        for (int row = 0; row < 4; row++) {
            for (int col = 0; col < 4; col++) {
                /* Bottom-to-top MPC pad ordering: row 3 = pads 0..3, row 0 = pads 12..15 */
                uint8_t pad = (uint8_t)((3 - row) * 4 + col);
                int px = 6 + col * 58;
                int py = 18 + row * 40;
                uint16_t acc = pad_accent_color(pad);
                bool hit = (s_kit.voices[pad].meter > 0.25f);
                uint16_t bg = s_kit.voices[pad].muted ? C_BG : (hit ? acc : C_PANEL2);
                uint16_t brd = (pad == sel) ? C_WHITE : (hit ? C_WHITE : C_BRD);
                p4_gfx_fill_rect(px, py, 54, 36, bg);
                p4_gfx_rect(px, py, 54, 36, brd);
                p4_gfx_text(px + 4, py + 13, drums16_get_info(pad)->short_name,
                            hit ? C_BG : (s_kit.voices[pad].muted ? C_MUTED : C_WHITE), bg, 1);
            }
        }

        /* 16-Step Sequencer Strip for Selected Drum (y=184..220) */
        p4_gfx_text(6, 184, drums16_get_info(sel)->full_name, pad_accent_color(sel), C_BG, 1);
        for (int s = 0; s < NUM_STEPS; s++) {
            int sx = 6 + s * 14;
            uint8_t v = s_patterns[pat][sel][s];
            bool cur = s_playing && (s == s_cur_step);
            uint16_t col = v >= 115 ? C_AMBER : (v > 0 ? pad_accent_color(sel) : C_PANEL);
            p4_gfx_fill_rect(sx, 196, 12, 24, col);
            p4_gfx_rect(sx, 196, 12, 24, cur ? C_WHITE : C_BRD);
        }

        p4_gfx_text(6, 226, s_toast, C_AMBER, C_BG, 1);
        return;
    }

    /* Native 1280x720 HD Touchscreen Layout */
    p4_settings_theme_t sth = {
        .synth_title = "P4-DRUMS", .bg = C_BG, .panel = C_PANEL, .panel2 = C_PANEL2,
        .border = C_BRD, .accent = C_AMBER, .accent2 = C_CYAN,
        .text = C_WHITE, .text_on_accent = C_BG, .muted = C_MUTED, .danger = C_RED,
    };
    if (p4_settings_is_open()) {
        p4_settings_draw(&sth);
        return;
    }

    p4_gfx_clear(C_BG);

    /* ---- Top Bar (y=0..62) ---- */
    p4_gfx_fill_rect(0, 0, 1280, 62, C_PANEL);
    p4_gfx_fill_rect(0, 61, 1280, 2, C_BRD);
    p4_gfx_text(20, 16, "P4-DRUMS", C_AMBER, C_PANEL, 3);

    /* Transport Buttons */
    draw_btn(214, 8, 104, 46, s_playing ? "PAUSE" : "PLAY",
             s_playing ? C_GREEN : C_PANEL2, s_playing ? C_BG : C_WHITE, C_GREEN);
    draw_btn(326, 8,  84, 46, "STOP", C_PANEL2, C_WHITE, C_BRD);
    draw_btn(418, 8,  80, 46, "REC",
             s_recording ? C_RED : C_PANEL2, C_WHITE, s_recording ? C_WHITE : C_RED);

    /* Page Tabs: PADS (Live) | SEQ (16-Step Sequencer) */
    uint8_t page = s_ui_page;
    draw_btn(514, 8, 96, 46, "PADS",
             page == 0 ? C_CYAN : C_PANEL2, page == 0 ? C_BG : C_WHITE, page == 0 ? C_WHITE : C_CYAN);
    draw_btn(618, 8, 96, 46, "SEQ",
             page == 1 ? C_AMBER : C_PANEL2, page == 1 ? C_BG : C_WHITE, page == 1 ? C_WHITE : C_AMBER);

    /* Pattern Selector Buttons A B C D */
    for (int p = 0; p < NUM_PATTERNS; p++) {
        char pl[2] = { (char)('A' + p), '\0' };
        bool active = (p == pat);
        draw_btn(730 + p * 52, 8, 46, 46, pl,
                 active ? C_AMBER : C_PANEL2, active ? C_BG : C_WHITE, active ? C_WHITE : C_BRD);
    }

    /* Status / USB Pad Controller Readout */
    char info_s[32];
    if (mst && mst->connected) {
        snprintf(info_s, sizeof(info_s), "USB:%.11s", p4_surface_active_profile_name());
        p4_gfx_text(948, 12, info_s, C_GREEN, C_PANEL, 2);
    } else {
        p4_gfx_text(948, 12, "USB: READY", C_MUTED, C_PANEL, 2);
    }
    char cpu_s[32];
    snprintf(cpu_s, sizeof(cpu_s), "%3dB %.1f%%", (int)(s_bpm + 0.5f), ast ? ast->cpu_load_pct : 0.0f);
    p4_gfx_text(948, 36, cpu_s, C_CYAN, C_PANEL, 2);

    /* Global Settings Button */
    draw_btn(1164, 8, 96, 46, "SET", C_PANEL2, C_AMBER, C_AMBER);

    const drums16_info_t *sinfo = drums16_get_info(sel);
    uint16_t scol = pad_accent_color(sel);

    if (page == 0) {
        /* ================================================================
         * PAGE 0: LIVE PERFORMANCE DRUM PADS (No sequencer redraws!)
         * ================================================================ */
        const int pad_x0 = 24, pad_y0 = 78;
        const int pad_w = 166, pad_h = 148, pad_gx = 12, pad_gy = 10;
        for (int row = 0; row < 4; row++) {
            for (int col = 0; col < 4; col++) {
                /* MPC-style bottom-to-top pad layout matching M-VAVE SMC-PAD & Akai pads! */
                uint8_t pad = (uint8_t)((3 - row) * 4 + col);
                int x = pad_x0 + col * (pad_w + pad_gx);
                int y = pad_y0 + row * (pad_h + pad_gy);
                const drums16_info_t *di = drums16_get_info(pad);
                uint16_t acc = pad_accent_color(pad);
                float m = s_kit.voices[pad].meter;
                bool muted = s_kit.voices[pad].muted;
                bool is_sel = (pad == sel);
                bool hit = (m > 0.25f) && !muted;

                uint16_t bg = muted ? C_BG : (hit ? acc : C_PANEL2);
                uint16_t brd = is_sel ? C_WHITE : (hit ? C_WHITE : acc);
                p4_gfx_fill_rect(x, y, pad_w, pad_h, bg);
                p4_gfx_rect(x, y, pad_w, pad_h, brd);
                if (is_sel) p4_gfx_rect(x + 1, y + 1, pad_w - 2, pad_h - 2, C_WHITE);

                /* Pad number & MIDI note */
                char num_s[16];
                snprintf(num_s, sizeof(num_s), "P%02u  N%u", (unsigned)(pad + 1), (unsigned)di->gm_note);
                p4_gfx_text(x + 10, y + 12, num_s, hit ? C_BG : C_MUTED, bg, 1);

                /* Drum Name */
                int nw = (int)strlen(di->short_name) * 18;
                p4_gfx_text(x + (pad_w - nw) / 2, y + 54, di->short_name,
                            hit ? C_BG : (muted ? C_MUTED : C_WHITE), bg, 3);

                /* Mute badge or hit meter bar */
                if (muted) {
                    p4_gfx_text(x + 10, y + 114, "MUTED", C_RED, bg, 2);
                } else {
                    int mw = (int)(m * (float)(pad_w - 20));
                    p4_gfx_fill_rect(x + 10, y + 126, pad_w - 20, 8, C_PANEL);
                    if (mw > 0) p4_gfx_fill_rect(x + 10, y + 126, mw, 8, hit ? C_WHITE : acc);
                }
            }
        }

        /* ---- Right: Kit Patch Switcher + Selected Drum Voice & Groove Panel ---- */
        /* Drum Kit Patch Selector Bar (y=78..126) */
        draw_btn(748,  78, 56, 46, "<", C_PANEL2, C_AMBER, C_AMBER);
        p4_gfx_fill_rect(812, 78, 380, 46, C_PANEL);
        p4_gfx_rect(812, 78, 380, 46, C_AMBER);
        char kit_hdr[44];
        snprintf(kit_hdr, sizeof(kit_hdr), "KIT %u/8: %s",
                 (unsigned)(s_kit.kit_idx + 1), drums16_get_kit_name(s_kit.kit_idx));
        int kw = (int)strlen(kit_hdr) * 12;
        p4_gfx_text(812 + (380 - kw) / 2, 93, kit_hdr, C_AMBER, C_PANEL, 2);
        draw_btn(1200, 78, 56, 46, ">", C_PANEL2, C_AMBER, C_AMBER);

        /* Selected Pad Header + Action Buttons Row (y=134..182) */
        p4_gfx_fill_rect(748, 134, 246, 48, C_PANEL);
        p4_gfx_rect(748, 134, 246, 48, scol);
        char hdr_sel[28];
        snprintf(hdr_sel, sizeof(hdr_sel), "P%02u: %.12s", (unsigned)(sel + 1), sinfo->full_name);
        p4_gfx_text(758, 150, hdr_sel, scol, C_PANEL, 2);

        draw_btn(1004, 134, 122, 48, s_kit.voices[sel].muted ? "UNMUTE" : "MUTE",
                 s_kit.voices[sel].muted ? C_RED : C_PANEL2, C_WHITE, C_RED);
        draw_btn(1134, 134, 122, 48, "RESET", C_PANEL2, C_CYAN, C_BRD);

        /* 4 Per-Voice Sliders + 3 Global Groove Sliders (y=204..616) */
        char vbuf[20];
        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_kit.voices[sel].tune * 100.0f));
        draw_slider(748, 204, 246, 32, "TUNE",  vbuf, s_kit.voices[sel].tune,  scol);

        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_kit.voices[sel].decay * 100.0f));
        draw_slider(1010, 204, 246, 32, "DECAY", vbuf, s_kit.voices[sel].decay, scol);

        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_kit.voices[sel].tone * 100.0f));
        draw_slider(748, 286, 246, 32, "TONE",  vbuf, s_kit.voices[sel].tone,  scol);

        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_kit.voices[sel].level * 100.0f));
        draw_slider(1010, 286, 246, 32, "LEVEL", vbuf, s_kit.voices[sel].level, scol);

        float bpm_norm = (s_bpm - 60.0f) / 140.0f;
        snprintf(vbuf, sizeof(vbuf), "%3d BPM", (int)(s_bpm + 0.5f));
        draw_slider(748, 382, 508, 34, "TEMPO", vbuf, bpm_norm, C_AMBER);

        snprintf(vbuf, sizeof(vbuf), "%2d%%", (int)(s_swing * 100.0f + 0.5f));
        draw_slider(748, 466, 246, 34, "SWING", vbuf, s_swing / 0.60f, C_CYAN);

        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_drive * 100.0f + 0.5f));
        draw_slider(1010, 466, 246, 34, "PUNCH", vbuf, s_drive, C_ORANGE);

        /* Velocity Tracking Slider + Curve Selector (y=544..614) */
        snprintf(vbuf, sizeof(vbuf), "%3d%%", (int)(s_kit.vel_track.depth * 100.0f + 0.5f));
        draw_slider(748, 540, 320, 30, "VEL TRACK", vbuf, s_kit.vel_track.depth, C_GREEN);

        char cv_lbl[20];
        snprintf(cv_lbl, sizeof(cv_lbl), "VEL:%s", p4_vel_curve_name(s_kit.vel_track.curve));
        draw_btn(1082, 550, 174, 42, cv_lbl,
                 s_kit.vel_track.curve == P4_VEL_CURVE_FIXED ? C_AMBER : C_PANEL2,
                 s_kit.vel_track.curve == P4_VEL_CURVE_FIXED ? C_BG : C_GREEN, C_GREEN);

        /* Live Velocity Readout + Toast Banner (y=612..698) */
        p4_gfx_fill_rect(748, 612, 508, 86, C_PANEL);
        p4_gfx_rect(748, 612, 508, 86, C_BRD);
        char vel_s[32];
        snprintf(vel_s, sizeof(vel_s), "VEL %03u/127", (unsigned)s_kit.vel_track.last_midi);
        p4_gfx_text(764, 624, vel_s, C_GREEN, C_PANEL, 2);
        int vbar_w = (int)(s_kit.vel_track.last_shaped * 304.0f);
        p4_gfx_fill_rect(936, 626, 304, 16, C_BG);
        if (vbar_w > 0) {
            uint16_t vcol = (s_kit.vel_track.last_shaped > 0.82f) ? C_ORANGE :
                            ((s_kit.vel_track.last_shaped > 0.45f) ? C_AMBER : C_GREEN);
            p4_gfx_fill_rect(936, 626, vbar_w, 16, vcol);
        }
        p4_gfx_rect(936, 626, 304, 16, C_BRD);
        p4_gfx_text(764, 662, s_toast_ticks > 0 ? s_toast : "PAD Y-POS OR SMC-PAD CONTROLS VELOCITY",
                    s_toast_ticks > 0 ? C_AMBER : C_MUTED, C_PANEL, 1);
    } else {
        /* ================================================================
         * PAGE 1: DEDICATED 16-STEP PATTERN SEQUENCER
         * ================================================================ */
        /* Top: 2x8 Compact Drum Track Selector (x=24..1256, y=76..226) */
        const int tx0 = 24, ty0 = 76, tw = 148, th = 68, tgx = 8, tgy = 10;
        for (int row = 0; row < 2; row++) {
            for (int col = 0; col < 8; col++) {
                uint8_t d = (uint8_t)(row * 8 + col);
                int x = tx0 + col * (tw + tgx);
                int y = ty0 + row * (th + tgy);
                const drums16_info_t *di = drums16_get_info(d);
                uint16_t acc = pad_accent_color(d);
                bool is_sel = (d == sel);
                bool muted = s_kit.voices[d].muted;
                bool hit = (s_kit.voices[d].meter > 0.25f) && !muted;

                /* Check if this track has any active steps in current pattern */
                bool has_steps = false;
                for (int s = 0; s < NUM_STEPS; s++) {
                    if (s_patterns[pat][d][s] > 0) { has_steps = true; break; }
                }

                uint16_t bg = muted ? C_BG : (hit ? acc : (is_sel ? C_PANEL2 : C_PANEL));
                uint16_t brd = is_sel ? C_WHITE : (has_steps ? acc : C_BRD);
                p4_gfx_fill_rect(x, y, tw, th, bg);
                p4_gfx_rect(x, y, tw, th, brd);
                if (is_sel) p4_gfx_rect(x + 1, y + 1, tw - 2, th - 2, C_WHITE);

                char num_s[8]; snprintf(num_s, sizeof(num_s), "%02u", (unsigned)(d + 1));
                p4_gfx_text(x + 8, y + 8, num_s, hit ? C_BG : C_MUTED, bg, 1);
                if (muted) p4_gfx_text(x + tw - 32, y + 8, "MUT", C_RED, bg, 1);
                else if (has_steps) p4_gfx_fill_rect(x + tw - 14, y + 8, 8, 8, hit ? C_BG : acc);

                int nw = (int)strlen(di->short_name) * 12;
                p4_gfx_text(x + (tw - nw) / 2, y + 32, di->short_name,
                            hit ? C_BG : (muted ? C_MUTED : C_WHITE), bg, 2);
            }
        }

        /* Middle: Selected Track Banner + Pattern Actions (y=244..294) */
        p4_gfx_fill_rect(24, 244, 676, 50, C_PANEL);
        p4_gfx_rect(24, 244, 676, 50, scol);
        char seq_lbl[56];
        snprintf(seq_lbl, sizeof(seq_lbl), "TRACK %02u: %s  (PAT %c)",
                 (unsigned)(sel + 1), sinfo->full_name, 'A' + pat);
        p4_gfx_text(40, 261, seq_lbl, scol, C_PANEL, 2);

        draw_btn(714,  244, 126, 50, s_kit.voices[sel].muted ? "UNMUTE" : "MUTE",
                 s_kit.voices[sel].muted ? C_RED : C_PANEL2, C_WHITE, C_RED);
        draw_btn(852,  244, 126, 50, "CLR TRK", C_PANEL2, C_AMBER, C_BRD);
        draw_btn(990,  244, 126, 50, "CLR PAT", C_PANEL2, C_ORANGE, C_BRD);
        draw_btn(1128, 244, 128, 50, "RESET",   C_PANEL2, C_CYAN, C_BRD);

        /* Bottom: Spacious 2x8 (16-Step) Sequencer Grid (x=24..1256, y=312..698) */
        const int sx0 = 24, sy0 = 314, sw = 146, sh = 178, sgx = 10, sgy = 16;
        for (int s = 0; s < NUM_STEPS; s++) {
            int row = s / 8;
            int col = s % 8;
            int beat_extra = (col >= 4) ? 6 : 0;
            int x = sx0 + col * (sw + sgx) + beat_extra;
            int y = sy0 + row * (sh + sgy);
            uint8_t v = s_patterns[pat][sel][s];
            bool is_cur = s_playing && (s == s_cur_step);
            bool is_beat = ((s & 3) == 0);

            uint16_t bg = C_PANEL;
            if (v >= 115)      bg = C_AMBER;
            else if (v > 0)    bg = scol;
            else if (is_beat)  bg = C_PANEL2;

            uint16_t brd = is_cur ? C_WHITE : (v > 0 ? C_WHITE : C_BRD);
            p4_gfx_fill_rect(x, y, sw, sh, bg);
            p4_gfx_rect(x, y, sw, sh, brd);
            if (is_cur) {
                p4_gfx_rect(x + 1, y + 1, sw - 2, sh - 2, C_WHITE);
                p4_gfx_fill_rect(x + 10, y + 10, sw - 20, 10, C_WHITE);
            }

            char sn[8]; snprintf(sn, sizeof(sn), "STEP %02d", s + 1);
            p4_gfx_text(x + 30, y + 36, sn, (v > 0) ? C_BG : C_MUTED, bg, 2);

            const char *st = (v >= 115) ? "ACCENT" : (v > 0 ? "HIT" : "OFF");
            int stw = (int)strlen(st) * 18;
            p4_gfx_text(x + (sw - stw) / 2, y + 86, st, (v > 0) ? C_BG : C_WHITE, bg, 3);

            /* Velocity indicator bar */
            p4_gfx_fill_rect(x + 14, y + 148, sw - 28, 10, C_BG);
            if (v > 0) {
                int vw = (int)(((float)v / 127.0f) * (float)(sw - 28));
                p4_gfx_fill_rect(x + 14, y + 148, vw, 10, (v >= 115) ? C_WHITE : C_AMBER);
            }
        }
    }
}

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev || p4_display_width() < 1000) return;
    if (p4_settings_handle_touch(ev, NULL)) { s_ui_dirty = true; return; }
    if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) return;

    if (ev->type == P4_TOUCH_DOWN) {
        /* Top bar buttons */
        if (p4_touch_in_rect(ev, 214, 8, 104, 46)) { p4_ctrl_set_value(CTRL_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 326, 8,  84, 46)) { p4_ctrl_set_value(CTRL_STOP, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 418, 8,  80, 46)) { p4_ctrl_set_value(CTRL_REC,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
        if (p4_touch_in_rect(ev, 514, 8,  96, 46)) { s_ui_page = 0; s_ui_dirty = true; return; }
        if (p4_touch_in_rect(ev, 618, 8,  96, 46)) { s_ui_page = 1; s_ui_dirty = true; return; }
        if (p4_touch_in_rect(ev, 1164, 8, 96, 46)) { p4_settings_open(); s_ui_dirty = true; return; }

        /* Pattern A/B/C/D buttons */
        for (int p = 0; p < NUM_PATTERNS; p++) {
            if (p4_touch_in_rect(ev, 730 + p * 52, 8, 46, 46)) {
                s_cur_pat = (uint8_t)p;
                char b[24]; snprintf(b, sizeof(b), "PATTERN %c", 'A' + p);
                set_toast(b);
                return;
            }
        }

        if (s_ui_page == 0) {
            /* Page 0: 4x4 Drum Pads (MPC bottom-to-top order) */
            const int pad_x0 = 24, pad_y0 = 78, pad_w = 166, pad_h = 148, pad_gx = 12, pad_gy = 10;
            for (int row = 0; row < 4; row++) {
                for (int col = 0; col < 4; col++) {
                    int x = pad_x0 + col * (pad_w + pad_gx);
                    int y = pad_y0 + row * (pad_h + pad_gy);
                    if (p4_touch_in_rect(ev, x, y, pad_w, pad_h)) {
                        uint8_t pad = (uint8_t)((3 - row) * 4 + col);
                        float tvel = p4_vel_from_touch_y(ev->y, y, pad_h, 0.22f);
                        trigger_pad_from_ui_or_midi(pad, tvel);
                        return;
                    }
                }
            }

            /* Page 0: Kit Switcher & Right action buttons */
            if (p4_touch_in_rect(ev, 748,  78,  56, 46)) { p4_ctrl_set_value(CTRL_KIT_PREV,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 1200, 78,  56, 46)) { p4_ctrl_set_value(CTRL_KIT_NEXT,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 812,  78, 380, 46)) { p4_ctrl_set_value(CTRL_KIT_NEXT,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 1004, 134, 122, 48)) { p4_ctrl_set_value(CTRL_MUTE_SEL,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 1134, 134, 122, 48)) { p4_ctrl_set_value(CTRL_RESET_FAC, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 1082, 550, 174, 42)) { p4_ctrl_set_value(CTRL_VEL_CURVE, 1.0f, P4_CTRL_SRC_HARDWARE); return; }
        } else {
            /* Page 1: 2x8 Track Selector */
            const int tx0 = 24, ty0 = 76, tw = 148, th = 68, tgx = 8, tgy = 10;
            for (int row = 0; row < 2; row++) {
                for (int col = 0; col < 8; col++) {
                    int x = tx0 + col * (tw + tgx);
                    int y = ty0 + row * (th + tgy);
                    if (p4_touch_in_rect(ev, x, y, tw, th)) {
                        uint8_t d = (uint8_t)(row * 8 + col);
                        trigger_pad_from_ui_or_midi(d, 0.80f);
                        return;
                    }
                }
            }

            /* Page 1: Pattern / Track Actions */
            if (p4_touch_in_rect(ev, 714,  244, 126, 50)) { p4_ctrl_set_value(CTRL_MUTE_SEL,  1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 852,  244, 126, 50)) { p4_ctrl_set_value(CTRL_CLR_TRK,   1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 990,  244, 126, 50)) { p4_ctrl_set_value(CTRL_CLR_PAT,   1.0f, P4_CTRL_SRC_HARDWARE); return; }
            if (p4_touch_in_rect(ev, 1128, 244, 128, 50)) { p4_ctrl_set_value(CTRL_RESET_FAC, 1.0f, P4_CTRL_SRC_HARDWARE); return; }

            /* Page 1: 2x8 (16-Step) Sequencer buttons (cycle OFF -> HIT -> ACCENT -> OFF) */
            const int sx0 = 24, sy0 = 314, sw = 146, sh = 178, sgx = 10, sgy = 16;
            for (int s = 0; s < NUM_STEPS; s++) {
                int row = s / 8;
                int col = s % 8;
                int x = sx0 + col * (sw + sgx) + ((col >= 4) ? 6 : 0);
                int y = sy0 + row * (sh + sgy);
                if (p4_touch_in_rect(ev, x, y, sw, sh)) {
                    uint8_t cur = s_patterns[s_cur_pat][s_sel_drum][s];
                    uint8_t next = (cur == 0) ? 98 : ((cur < 115) ? 127 : 0);
                    s_patterns[s_cur_pat][s_sel_drum][s] = next;
                    s_ui_dirty = true;
                    return;
                }
            }
        }
    }

    /* Smooth Touch Sliders on Page 0 (respond on DOWN & MOVE) */
    if (s_ui_page == 0) {
        if (p4_touch_in_rect(ev, 748, 204, 246, 60)) {
            p4_ctrl_set_value(CTRL_TUNE,  (float)(ev->x - 748) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 1010, 204, 246, 60)) {
            p4_ctrl_set_value(CTRL_DECAY, (float)(ev->x - 1010) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 748, 286, 246, 60)) {
            p4_ctrl_set_value(CTRL_TONE,  (float)(ev->x - 748) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 1010, 286, 246, 60)) {
            p4_ctrl_set_value(CTRL_LEVEL, (float)(ev->x - 1010) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 748, 382, 508, 62)) {
            p4_ctrl_set_value(CTRL_BPM,   (float)(ev->x - 748) / 508.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 748, 466, 246, 62)) {
            p4_ctrl_set_value(CTRL_SWING, (float)(ev->x - 748) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 1010, 466, 246, 62)) {
            p4_ctrl_set_value(CTRL_DRIVE, (float)(ev->x - 1010) / 246.0f, P4_CTRL_SRC_HARDWARE);
        } else if (p4_touch_in_rect(ev, 748, 540, 320, 56)) {
            p4_ctrl_set_value(CTRL_VEL_DEPTH, (float)(ev->x - 748) / 320.0f, P4_CTRL_SRC_HARDWARE);
        }
    }
}

static void register_controls(void)
{
    static const p4_ctrl_desc_t ctrls[] = {
        { .id = CTRL_PLAY,      .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Transport", .label = "PLAY/PAUSE", .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_STOP,      .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Transport", .label = "STOP",       .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_REC,       .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Transport", .label = "LIVE REC",   .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_PAT_PREV,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Pattern",   .label = "< PAT",      .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_PAT_NEXT,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Pattern",   .label = "PAT >",      .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_KIT_PREV,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Drum Kit",  .label = "< KIT",      .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_KIT_NEXT,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Drum Kit",  .label = "KIT >",      .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_MUTE_SEL,  .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Voice",     .label = "MUTE",       .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_CLR_TRK,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Pattern",   .label = "CLR TRK",    .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_CLR_PAT,   .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Pattern",   .label = "CLR PAT",    .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_RESET_FAC, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Pattern",   .label = "RESET",      .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_TUNE,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Voice",     .label = "Tune",       .def = 0.50f, .midi_cc = 70, .midi_note = -1 },
        { .id = CTRL_DECAY,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Voice",     .label = "Decay",      .def = 0.50f, .midi_cc = 71, .midi_note = -1 },
        { .id = CTRL_TONE,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Voice",     .label = "Tone",       .def = 0.50f, .midi_cc = 72, .midi_note = -1 },
        { .id = CTRL_LEVEL,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Voice",     .label = "Level",      .def = 0.90f, .midi_cc = 73, .midi_note = -1 },
        { .id = CTRL_BPM,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Groove",    .label = "BPM",        .def = 0.428f,.midi_cc = 74, .midi_note = -1 },
        { .id = CTRL_SWING,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Groove",    .label = "Swing",      .def = 0.00f, .midi_cc = 75, .midi_note = -1 },
        { .id = CTRL_DRIVE,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Master",    .label = "Punch",      .def = 0.28f, .midi_cc = 76, .midi_note = -1 },
        { .id = CTRL_VEL_DEPTH, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Velocity",  .label = "Vel Track",  .def = 0.85f, .midi_cc = 77, .midi_note = -1 },
        { .id = CTRL_VEL_CURVE, .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_BUTTON, .group = "Velocity",  .label = "Vel Curve",  .midi_cc = -1, .midi_note = -1 },
        { .id = CTRL_VOLUME,    .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Master",    .label = "Master",     .def = 0.95f, .midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_register(&ctrls[i]);
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "=== P4-DRUMS: 16-Voice Analog/FM Drum Machine & Step Sequencer ===");

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));
    ESP_ERROR_CHECK(p4_display_init_native(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));

    p4_splash_config_t splash = {
        .title = "P4-DRUMS",
        .subtitle = "16-VOICE DRUM MACHINE + SEQUENCER",
        .version = "P4-1 SYNTH LAYER 1 SDK",
        .theme = P4_SPLASH_GROOVEBOX,
        .accent_col = C_AMBER,
        .accent2_col = C_CYAN,
        .duration_ms = 1100,
    };
    p4_splash_show(&splash);

    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));
    p4_sd_init();

    drums16_init(&s_kit, (float)cfg.sample_rate);
    load_factory_patterns();

    ESP_ERROR_CHECK(p4_controls_init("P4-DRUMS 16-Voice Sequencer", "layer1_drums"));
    register_controls();
    p4_controls_set_callback(handle_ctrl, NULL);
    sync_controls_to_selected_drum();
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

    /* Universal USB-MIDI Pad Surface (M-VAVE SMC-PAD, Akai MPK Mini Mk4, Arturia, Novation, Generic GM) */
    ESP_ERROR_CHECK(p4_surface_init(on_surface_event, NULL));
    p4_usb_midi_config_t midi_cfg = P4_USB_MIDI_CONFIG_DEFAULT();
    midi_cfg.forward_to_audio = false;
    midi_cfg.event_cb = on_midi_event;
    ESP_ERROR_CHECK(p4_usb_midi_start(&midi_cfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    p4_audio_stats_t ast;
    p4_usb_midi_status_t mst;
    uint16_t prev_lit = 0;
    uint8_t  prev_step = 0xFF;
    bool     prev_midi_conn = false;
    bool     prev_meters_active = false;
    int      idle_ticks = 0;

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(33));
        bool toast_expired = false;
        if (s_toast_ticks > 0) {
            s_toast_ticks--;
            if (s_toast_ticks == 0) toast_expired = true;
        }

        p4_audio_get_stats(&ast);
        p4_usb_midi_get_status(&mst);

        /* Sync RGB pad LEDs on connected M-VAVE SMC-PAD / Akai MPK Mini Mk4 */
        if (mst.connected) {
            uint16_t lit = s_pad_flash_mask;
            s_pad_flash_mask = 0;
            for (uint8_t p = 0; p < DRUMS16_COUNT; p++) {
                bool on_now  = ((lit >> p) & 1U) != 0;
                bool on_prev = ((prev_lit >> p) & 1U) != 0;
                if (on_now) {
                    p4_surface_set_pad_rgb(p, 251, 191, 36);
                } else if (on_prev) {
                    if (p == s_sel_drum) p4_surface_set_pad_rgb(p, 56, 189, 248);
                    else                 p4_surface_set_pad_rgb(p, 0, 0, 0);
                }
            }
            prev_lit = lit;
        }

        /* Dirty-driven UI refresh: zero full-frame redraws while idle */
        bool meters_active = false;
        for (uint8_t p = 0; p < DRUMS16_COUNT; p++) {
            if (s_kit.voices[p].meter > 0.02f) { meters_active = true; break; }
        }
        bool step_changed = s_playing && (s_cur_step != prev_step);
        bool need_draw = s_ui_dirty || p4_settings_is_open() ||
                         meters_active || prev_meters_active ||
                         step_changed || toast_expired ||
                         (mst.connected != prev_midi_conn) ||
                         (++idle_ticks >= 30);

        if (need_draw) {
            s_ui_dirty = false;
            prev_step = s_cur_step;
            prev_midi_conn = mst.connected;
            prev_meters_active = meters_active;
            idle_ticks = 0;
            render_ui(&ast, &mst);
            p4_display_present();
        }
    }
}
