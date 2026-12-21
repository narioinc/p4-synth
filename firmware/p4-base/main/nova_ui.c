#include "nova_ui.h"

#include <stdio.h>
#include <string.h>
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"

void nova_ui_register_controls(void)
{
    static const p4_ctrl_desc_t ctrls[] = {
        /* Transport & Performance (Illuminated LED Buttons) */
        { .id = NOVA_CTRL_PLAY,     .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "PLAY",    .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_REC,      .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "REC",     .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_ARP,      .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "ARP",     .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_TAPE,     .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "TAPE SD", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_GEN,      .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "GEN",     .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_MUTE,     .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Transport", .label = "MUTE",    .def = 0.0f, .midi_cc = -1, .midi_note = -1 },

        /* 5 Display Pages */
        { .id = NOVA_CTRL_PG_MIX,   .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "MIX",     .def = 1.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_PG_SEQ,   .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "SEQ",     .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_PG_SYNTH, .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "SYNTH",   .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_PG_FX,    .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "FX",      .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_PG_SD,    .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "SD CARD", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },

        /* Track & SD Studio Encoders / Actions */
        { .id = NOVA_CTRL_TRK_ENC,  .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "TRACK",   .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SMP_ENC,  .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "SAMPLE",  .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SLOT_ENC, .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "SD SLOT", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SD_SAVE,  .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Track & SD",.label = "SAVE SD", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SD_LOAD,  .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Track & SD",.label = "LOAD SD", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },

        /* Synth & Filter (270-deg Rotary Knobs) */
        { .id = NOVA_CTRL_SHAPE,    .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Synth",     .label = "Shape",   .def = 0.65f,.midi_cc = 70, .midi_note = -1 },
        { .id = NOVA_CTRL_TIMBRE,   .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Synth",     .label = "Timbre",  .def = 0.35f,.midi_cc = 1,  .midi_note = -1 },
        { .id = NOVA_CTRL_CUTOFF,   .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Synth",     .label = "Cutoff",  .def = 0.58f,.midi_cc = 74, .midi_note = -1 },
        { .id = NOVA_CTRL_RESO,     .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Synth",     .label = "Reso",    .def = 0.42f,.midi_cc = 71, .midi_note = -1 },
        { .id = NOVA_CTRL_ATTACK,   .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Envelope",  .label = "Attack",  .def = 0.02f,.midi_cc = 73, .midi_note = -1 },
        { .id = NOVA_CTRL_DECAY,    .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Envelope",  .label = "Decay",   .def = 0.28f,.midi_cc = 75, .midi_note = -1 },
        { .id = NOVA_CTRL_SUSTAIN,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Envelope",  .label = "Sustain", .def = 0.35f,.midi_cc = 76, .midi_note = -1 },
        { .id = NOVA_CTRL_RELEASE,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Envelope",  .label = "Release", .def = 0.22f,.midi_cc = 72, .midi_note = -1 },

        /* Clock, FX & Master */
        { .id = NOVA_CTRL_BPM,      .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "BPM",     .def = 0.43f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_TRK_VOL,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Trk Vol", .def = 0.78f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_DLY_MIX,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Delay",   .def = 0.28f,.midi_cc = 94, .midi_note = -1 },
        { .id = NOVA_CTRL_DLY_FB,   .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Dly FB",  .def = 0.49f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_REV_MIX,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Reverb",  .def = 0.25f,.midi_cc = 91, .midi_note = -1 },
        { .id = NOVA_CTRL_DRIVE,    .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Drive",   .def = 0.18f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_GAIN,     .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Gain",    .def = 0.35f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_VOLUME,   .type = P4_CTRL_FADER,   .widget = P4_WIDGET_SLIDER,  .group = "FX & Mix",  .label = "Master",  .def = 0.95f,.midi_cc = 7,  .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_register(&ctrls[i]);
    }
}

/* Color Palette */
#define C_BG      p4_rgb565(8, 12, 22)
#define C_PANEL   p4_rgb565(17, 25, 44)
#define C_BORDER  p4_rgb565(38, 56, 88)
#define C_CYAN    p4_rgb565(56, 189, 248)
#define C_VIOLET  p4_rgb565(167, 139, 250)
#define C_GREEN   p4_rgb565(52, 211, 153)
#define C_AMBER   p4_rgb565(251, 191, 36)
#define C_RED     p4_rgb565(244, 63, 94)
#define C_WHITE   p4_rgb565(241, 245, 249)
#define C_MUTED   p4_rgb565(120, 140, 170)

static uint16_t track_color(int t)
{
    switch (t) {
    case 0: return C_CYAN;
    case 1: return C_VIOLET;
    case 2: return C_GREEN;
    default: return C_AMBER;
    }
}

static const char *track_name(int t)
{
    static const char *names[4] = { "VA-POLY", "FM-4OP", "SAMPLER", "DRUMS" };
    return names[t & 3];
}

static void draw_bar(int x, int y, int w, int h, float val, uint16_t fg)
{
    if (val < 0.0f) val = 0.0f;
    if (val > 1.0f) val = 1.0f;
    p4_gfx_fill_rect(x, y, w, h, C_PANEL);
    int fw = (int)(val * (float)(w - 2));
    if (fw > 0) p4_gfx_fill_rect(x + 1, y + 1, fw, h - 2, fg);
    p4_gfx_rect(x, y, w, h, C_BORDER);
}

static void draw_header(const nova_ui_snapshot_t *snap, const p4_sd_status_t *sdt)
{
    p4_gfx_fill_rect(0, 0, 240, 24, C_PANEL);
    p4_gfx_hline(0, 24, 240, C_CYAN);

    /* Title / Page */
    static const char *pg_names[NOVA_NUM_PAGES] = { "MIX", "SEQ", "SYN", "FX", "SD" };
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "NOVA:%s", pg_names[snap->page % NOVA_NUM_PAGES]);
    p4_gfx_text(6, 8, hdr, C_CYAN, C_PANEL, 1);

    /* BPM + Transport */
    snprintf(hdr, sizeof(hdr), "%3.0fBPM", snap->bpm);
    p4_gfx_text(74, 8, hdr, C_WHITE, C_PANEL, 1);

    if (snap->playing) p4_gfx_fill_rect(120, 7, 10, 10, C_GREEN);
    else               p4_gfx_rect(120, 7, 10, 10, C_MUTED);
    if (snap->recording) p4_gfx_fill_rect(134, 7, 10, 10, C_RED);

    /* SD / Tape badge */
    if (sdt->tape_recording) {
        snprintf(hdr, sizeof(hdr), "REC%02luS", (unsigned long)sdt->tape_seconds);
        p4_gfx_text(152, 8, hdr, C_RED, C_PANEL, 1);
    } else if (sdt->mounted) {
        p4_gfx_text(168, 8, "SD:OK", C_GREEN, C_PANEL, 1);
    } else {
        p4_gfx_text(168, 8, "NO SD", C_MUTED, C_PANEL, 1);
    }
}

static void draw_footer(const nova_ui_snapshot_t *snap, const p4_audio_stats_t *ast, const p4_usb_midi_status_t *mst)
{
    p4_gfx_fill_rect(0, 218, 240, 22, C_PANEL);
    p4_gfx_hline(0, 218, 240, C_BORDER);
    char foot[40];
    if (snap->toast_ticks > 0 && snap->toast[0] != '\0') {
        snprintf(foot, sizeof(foot), "> %-22.22s", snap->toast);
        p4_gfx_text(6, 225, foot, C_AMBER, C_PANEL, 1);
    } else {
        snprintf(foot, sizeof(foot), "DSP:%4.1f%% XR:%lu %s",
                 ast->cpu_load_pct, (unsigned long)ast->xruns,
                 mst->connected ? "MIDI:OK" : "MIDI:--");
        p4_gfx_text(6, 225, foot, C_MUTED, C_PANEL, 1);
    }
}

static void draw_page_mix(const nova_ui_snapshot_t *snap)
{
    /* Top: Real-Time Stereo Oscilloscope (y = 30..104) */
    p4_gfx_fill_rect(6, 30, 228, 72, C_PANEL);
    p4_gfx_rect(6, 30, 228, 72, C_BORDER);
    p4_gfx_hline(7, 66, 226, p4_rgb565(24, 38, 64));

    int prev_x = 10, prev_y = 66;
    for (int i = 0; i < NOVA_SCOPE_LEN; i++) {
        int x = 10 + (i * 220) / NOVA_SCOPE_LEN;
        int y = 66 - (int)(snap->scope[i] * 30 / 127);
        if (y < 33) y = 33;
        if (y > 99) y = 99;
        if (i > 0) p4_gfx_line(prev_x, prev_y, x, y, C_CYAN);
        prev_x = x; prev_y = y;
    }

    /* Bottom: 4-Track Mixer Strips (y = 110..212) */
    for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
        int y = 110 + t * 25;
        bool sel = (t == snap->active_track);
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        if (sel) p4_gfx_fill_rect(4, y - 2, 232, 22, p4_rgb565(22, 34, 58));

        char lbl[16];
        snprintf(lbl, sizeof(lbl), "%d:%-7s", t + 1, track_name(t));
        p4_gfx_text(8, y + 4, lbl, sel ? C_WHITE : col, sel ? p4_rgb565(22, 34, 58) : C_BG, 1);

        /* Volume bar + live peak overlay */
        draw_bar(72, y + 3, 122, 12, snap->tracks[t].volume, col);
        int pk_w = (int)(snap->trk_peak[t] * 118.0f);
        if (pk_w > 118) pk_w = 118;
        if (pk_w > 2) p4_gfx_fill_rect(73, y + 11, pk_w, 3, C_WHITE);

        p4_gfx_text(200, y + 4, snap->tracks[t].muted ? "MUTE" : "LIVE",
                    snap->tracks[t].muted ? C_RED : C_GREEN,
                    sel ? p4_rgb565(22, 34, 58) : C_BG, 1);
    }
}

static void draw_page_seq(const nova_ui_snapshot_t *snap)
{
    char title[36];
    snprintf(title, sizeof(title), "STEP %02u/16  TRK:%s", (unsigned)snap->cur_step + 1, track_name(snap->active_track));
    p4_gfx_text(8, 32, title, C_WHITE, C_BG, 1);

    /* 4 tracks x 16 steps visual grid */
    for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
        int y = 50 + t * 38;
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        bool sel = (t == snap->active_track);
        p4_gfx_text(8, y, track_name(t), sel ? C_WHITE : col, C_BG, 1);

        for (int s = 0; s < NOVA_NUM_STEPS; s++) {
            int sx = 8 + s * 14;
            int sy = y + 11;
            bool active = (snap->tracks[t].steps[s].note != 0);
            bool head   = (snap->playing && s == snap->cur_step);
            uint16_t fill = active ? col : C_PANEL;
            if (head) fill = active ? C_WHITE : C_BORDER;
            p4_gfx_fill_rect(sx, sy, 12, 18, fill);
            if ((s & 3) == 0) p4_gfx_hline(sx, sy - 2, 12, C_BORDER);
            if (sel && head) p4_gfx_rect(sx, sy, 12, 18, C_AMBER);
        }
    }
    p4_gfx_text(8, 204, "PRESS GEN FOR EUCLIDEAN!", C_MUTED, C_BG, 1);
}

static void draw_page_synth(const nova_ui_snapshot_t *snap)
{
    const nova_track_cfg_t *tc = &snap->tracks[snap->active_track];
    uint16_t col = track_color(snap->active_track);

    char hdr[36];
    snprintf(hdr, sizeof(hdr), "TRK %d: %s ENGINE", (int)snap->active_track + 1, track_name(snap->active_track));
    p4_gfx_text(8, 32, hdr, col, C_BG, 1);

    /* Live ADSR Envelope Curve Box (x=8..140, y=48..112) */
    p4_gfx_fill_rect(8, 48, 132, 64, C_PANEL);
    p4_gfx_rect(8, 48, 132, 64, C_BORDER);
    int x0 = 12, y_bot = 106, y_top = 54;
    int xa = x0 + 6 + (int)(tc->attack * 28.0f);
    int xd = xa + 8 + (int)(tc->decay  * 30.0f);
    int ys = y_bot - (int)(tc->sustain * (float)(y_bot - y_top));
    int xs = xd + 22;
    int xr = xs + 8 + (int)(tc->release * 26.0f);
    if (xr > 136) xr = 136;
    p4_gfx_line(x0, y_bot, xa, y_top, col);
    p4_gfx_line(xa, y_top, xd, ys,    col);
    p4_gfx_line(xd, ys,    xs, ys,    col);
    p4_gfx_line(xs, ys,    xr, y_bot, col);
    p4_gfx_text(14, 52, "ADSR", C_MUTED, C_PANEL, 1);

    /* Filter Cutoff / Reso Box (x=148..232, y=48..112) */
    p4_gfx_fill_rect(148, 48, 84, 64, C_PANEL);
    p4_gfx_rect(148, 48, 84, 64, C_BORDER);
    int fx = 156 + (int)(tc->cutoff * 56.0f);
    int fy_pk = 78 - (int)(tc->reso * 22.0f);
    p4_gfx_line(152, 78, fx - 6, 78, C_CYAN);
    p4_gfx_line(fx - 6, 78, fx, fy_pk, C_CYAN);
    p4_gfx_line(fx, fy_pk, fx + 12, 108, C_CYAN);
    p4_gfx_text(154, 52, "SVF", C_MUTED, C_PANEL, 1);

    /* Parameter Bars */
    p4_gfx_text(8, 122, "SHAPE",  C_MUTED, C_BG, 1); draw_bar(56, 120, 174, 12, tc->shape,   col);
    p4_gfx_text(8, 140, "TIMBRE", C_MUTED, C_BG, 1); draw_bar(56, 138, 174, 12, tc->timbre,  col);
    p4_gfx_text(8, 158, "CUTOFF", C_MUTED, C_BG, 1); draw_bar(56, 156, 174, 12, tc->cutoff,  C_CYAN);
    p4_gfx_text(8, 176, "RESO",   C_MUTED, C_BG, 1); draw_bar(56, 174, 174, 12, tc->reso,    C_AMBER);

    if (snap->active_track == NOVA_TRK_SAMPLER) {
        snprintf(hdr, sizeof(hdr), "WAV:%.20s", snap->active_sample_name);
        p4_gfx_text(8, 196, hdr, C_GREEN, C_BG, 1);
    }
}

static void draw_page_fx(const nova_ui_snapshot_t *snap)
{
    p4_gfx_text(8, 34, "MASTER PSRAM STEREO FX", C_CYAN, C_BG, 1);

    p4_gfx_text(8, 58,  "DELAY MIX", C_WHITE, C_BG, 1); draw_bar(8, 70,  224, 16, snap->delay_mix,  C_CYAN);
    p4_gfx_text(8, 96,  "DELAY FB",  C_WHITE, C_BG, 1); draw_bar(8, 108, 224, 16, snap->delay_fb,   C_VIOLET);
    p4_gfx_text(8, 134, "REVERB",    C_WHITE, C_BG, 1); draw_bar(8, 146, 224, 16, snap->reverb_mix, C_GREEN);
    p4_gfx_text(8, 172, "BUS DRIVE", C_WHITE, C_BG, 1); draw_bar(8, 184, 224, 16, snap->drive,      C_AMBER);
}

static void draw_page_sd(const nova_ui_snapshot_t *snap, const p4_sd_status_t *sdt)
{
    p4_gfx_text(8, 32, "MICROSD STUDIO (SLOT 0)", C_GREEN, C_BG, 1);

    /* SD Card Info Card */
    p4_gfx_fill_rect(8, 46, 224, 46, C_PANEL);
    p4_gfx_rect(8, 46, 224, 46, sdt->mounted ? C_GREEN : C_RED);
    char line[40];
    if (sdt->mounted) {
        snprintf(line, sizeof(line), "SD MOUNTED: %luMB FREE", (unsigned long)sdt->free_mb);
        p4_gfx_text(14, 54, line, C_GREEN, C_PANEL, 1);
        snprintf(line, sizeof(line), "WAVS:%d  DRUMS:%d", snap->num_sd_samples, snap->num_sd_drums);
        p4_gfx_text(14, 72, line, C_WHITE, C_PANEL, 1);
    } else {
        p4_gfx_text(14, 54, "NO MICROSD DETECTED", C_AMBER, C_PANEL, 1);
        p4_gfx_text(14, 72, "INSERT FAT32 SD & REBOOT", C_MUTED, C_PANEL, 1);
    }

    /* Tape Recorder Card */
    p4_gfx_fill_rect(8, 100, 224, 48, C_PANEL);
    p4_gfx_rect(8, 100, 224, 48, sdt->tape_recording ? C_RED : C_BORDER);
    if (sdt->tape_recording) {
        snprintf(line, sizeof(line), "TAPE REC: %.24s", sdt->tape_filename);
        p4_gfx_text(14, 108, line, C_RED, C_PANEL, 1);
        snprintf(line, sizeof(line), "TIME: %02lu:%02lu  48KHZ WAV",
                 (unsigned long)(sdt->tape_seconds / 60u), (unsigned long)(sdt->tape_seconds % 60u));
        p4_gfx_text(14, 126, line, C_WHITE, C_PANEL, 1);
    } else {
        p4_gfx_text(14, 108, "DIRECT-TO-SD TAPE REC", C_CYAN, C_PANEL, 1);
        p4_gfx_text(14, 126, "PRESS [TAPE SD] TO RECORD", C_MUTED, C_PANEL, 1);
    }

    /* Project Slots 1..8 */
    p4_gfx_text(8, 158, "PROJECT SLOTS (SAVE/LOAD)", C_WHITE, C_BG, 1);
    for (int i = 0; i < 8; i++) {
        int sx = 8 + i * 28;
        bool sel = (i == snap->project_slot);
        p4_gfx_fill_rect(sx, 174, 24, 28, sel ? C_CYAN : C_PANEL);
        p4_gfx_rect(sx, 174, 24, 28, sel ? C_WHITE : C_BORDER);
        char num[4]; snprintf(num, sizeof(num), "%d", i + 1);
        p4_gfx_text(sx + 9, 184, num, sel ? C_BG : C_WHITE, sel ? C_CYAN : C_PANEL, 1);
    }
}

void nova_ui_render(const nova_ui_snapshot_t *snap,
                    const p4_audio_stats_t *ast,
                    const p4_usb_midi_status_t *mst,
                    const p4_sd_status_t *sdt)
{
    static int s_prev_page = -1;
    if (s_prev_page != (int)snap->page) {
        p4_gfx_fill_rect(0, 25, 240, 193, C_BG);
        s_prev_page = (int)snap->page;
    }
    draw_header(snap, sdt);

    switch (snap->page) {
    case NOVA_PAGE_MIX:   draw_page_mix(snap);      break;
    case NOVA_PAGE_SEQ:   draw_page_seq(snap);      break;
    case NOVA_PAGE_SYNTH: draw_page_synth(snap);    break;
    case NOVA_PAGE_FX:    draw_page_fx(snap);       break;
    case NOVA_PAGE_SD:    draw_page_sd(snap, sdt);  break;
    default:              draw_page_mix(snap);      break;
    }

    draw_footer(snap, ast, mst);
}
