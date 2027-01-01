#include "nova_ui.h"

#include <stdio.h>
#include <string.h>
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_ui_widgets.h"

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
        { .id = NOVA_CTRL_PG_SET,   .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Pages",     .label = "SETTINGS",.def = 0.0f, .midi_cc = -1, .midi_note = -1 },

        /* Track & SD Studio Encoders / Actions */
        { .id = NOVA_CTRL_TRK_ENC,   .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "TRACK",   .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SMP_ENC,   .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "VOICE",   .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_VOICE_PREV,.type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Track & SD",.label = "VOICE -", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_VOICE_NEXT,.type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Track & SD",.label = "VOICE +", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SLOT_ENC,  .type = P4_CTRL_ENCODER, .widget = P4_WIDGET_ENCODER, .group = "Track & SD",.label = "SD SLOT", .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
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
        { .id = NOVA_CTRL_DRIVE,    .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Drive",   .def = 0.18f,.midi_cc = -1, .midi_note = -1,
          .hw = { .type = P4_HW_ADC, .gpio_a = -1, .gpio_b = -1, .gpio_push = -1, .led_gpio = -1, .adc_channel = 6, .adc_min = 20, .adc_max = 3400 } },
        { .id = NOVA_CTRL_GRAN_MIX, .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Granular",.def = 0.00f,.midi_cc = 92, .midi_note = -1 },
        { .id = NOVA_CTRL_GRAN_PIT, .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "GrPitch", .def = 0.50f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_GRAN_FRZ, .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "FX & Mix",  .label = "FREEZE",  .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SC_DUCK,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "SC Duck", .def = 0.25f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_MORPH_X,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Morph X", .def = 0.00f,.midi_cc = 16, .midi_note = -1 },
        { .id = NOVA_CTRL_MORPH_Y,  .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "FX & Mix",  .label = "Morph Y", .def = 0.00f,.midi_cc = 17, .midi_note = -1 },
        { .id = NOVA_CTRL_GAIN,     .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Settings",  .label = "Gain",    .def = 0.35f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_VOLUME,   .type = P4_CTRL_FADER,   .widget = P4_WIDGET_SLIDER,  .group = "Settings",  .label = "Master",  .def = 0.95f,.midi_cc = 7,  .midi_note = -1,
          .hw = { .type = P4_HW_ADC, .gpio_a = -1, .gpio_b = -1, .gpio_push = -1, .led_gpio = -1, .adc_channel = 5, .adc_min = 20, .adc_max = 3400 } },
        { .id = NOVA_CTRL_BRIGHT,   .type = P4_CTRL_FADER,   .widget = P4_WIDGET_SLIDER,  .group = "Settings",  .label = "Bright",  .def = 0.90f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SWING,    .type = P4_CTRL_POT,     .widget = P4_WIDGET_KNOB,    .group = "Settings",  .label = "Swing",   .def = 0.16f,.midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SPK_PA,   .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Settings",  .label = "SPEAKER", .def = 1.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_LINK_SYNC,.type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Settings",  .label = "LINK",    .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_PANIC,    .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Settings",  .label = "PANIC",   .def = 0.0f, .midi_cc = -1, .midi_note = -1 },
        { .id = NOVA_CTRL_SAVE_CFG, .type = P4_CTRL_BUTTON,  .widget = P4_WIDGET_BUTTON,  .group = "Settings",  .label = "SAVE CFG",.def = 0.0f, .midi_cc = -1, .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_register(&ctrls[i]);
    }
}

/* Color Palette */
#define C_BG      p4_rgb565(8, 12, 22)
#define C_PANEL   p4_rgb565(17, 25, 44)
#define C_PANEL2  p4_rgb565(24, 36, 62)
#define C_BORDER  p4_rgb565(46, 68, 108)
#define C_CYAN    p4_rgb565(56, 189, 248)
#define C_VIOLET  p4_rgb565(167, 139, 250)
#define C_GREEN   p4_rgb565(52, 211, 153)
#define C_AMBER   p4_rgb565(251, 191, 36)
#define C_RED     p4_rgb565(244, 63, 94)
#define C_WHITE   p4_rgb565(241, 245, 249)
#define C_MUTED   p4_rgb565(130, 150, 182)

static uint16_t track_color(int t)
{
    switch (t & 7) {
    case 0: return C_CYAN;
    case 1: return C_VIOLET;
    case 2: return C_GREEN;
    case 3: return C_AMBER;
    case 4: return C_RED;
    case 5: return C_CYAN;
    case 6: return C_VIOLET;
    default: return C_AMBER;
    }
}

static const char *track_name(int t)
{
    static const char *names[NOVA_NUM_TRACKS] = {
        "VA-POLY", "FM-4OP", "SAMPLER", "DRUMS",
        "ACID-303", "PLUCK-KS", "CHORD-PD", "PERC-FM"
    };
    return names[t & 7];
}

static void draw_bar(int x, int y, int w, int h, float val, uint16_t fg, int thumb_w)
{
    if (val < 0.0f) val = 0.0f;
    if (val > 1.0f) val = 1.0f;
    p4_gfx_fill_rect(x, y, w, h, C_PANEL);
    int inner_w = w - 4;
    if (inner_w < 1) inner_w = 1;
    int fw = (int)(val * (float)inner_w);
    if (fw > 0) p4_gfx_fill_rect(x + 2, y + 2, fw, h - 4, fg);
    p4_gfx_rect(x, y, w, h, C_BORDER);
    if (h >= 24) p4_gfx_rect(x + 1, y + 1, w - 2, h - 2, C_BORDER);

    int tx = x + 2 + fw - (thumb_w / 2);
    if (tx < x + 2) tx = x + 2;
    if (tx > x + w - 2 - thumb_w) tx = x + w - 2 - thumb_w;
    p4_gfx_fill_rect(tx, y + 2, thumb_w, h - 4, C_WHITE);
}

static void draw_btn(int x, int y, int w, int h, const char *txt, int scale, uint16_t bg, uint16_t fg, uint16_t border)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, border);
    if (h >= 32) p4_gfx_rect(x + 1, y + 1, w - 2, h - 2, border);
    int tw = (int)strlen(txt) * 6 * scale;
    int th = 8 * scale;
    p4_gfx_text(x + (w - tw) / 2, y + (h - th) / 2, txt, fg, bg, scale);
}

/* ============================================================================
 * Native 1280x720 HD Touchscreen Renderer (Waveshare 7-DSI-TOUCH-A)
 * ============================================================================ */
static void hd_draw_header(const nova_ui_snapshot_t *snap, const p4_audio_stats_t *ast,
                           const p4_usb_midi_status_t *mst, const p4_sd_status_t *sdt)
{
    p4_gfx_fill_rect(0, 0, 1280, 64, C_PANEL);
    p4_gfx_fill_rect(0, 63, 1280, 2, C_CYAN);

    p4_gfx_text(18, 20, "P4-NOVA", C_CYAN, C_PANEL, 3);

    char bpm_s[16];
    snprintf(bpm_s, sizeof(bpm_s), "%3.0f BPM", snap->bpm);
    draw_btn(256, 8, 176, 48, bpm_s, 2, C_PANEL2, C_WHITE, C_BORDER);

    draw_btn(448, 8, 136, 48, snap->playing ? "STOP" : "PLAY", 2,
             snap->playing ? C_GREEN : C_PANEL2,
             snap->playing ? C_BG : C_WHITE,
             snap->playing ? C_WHITE : C_BORDER);

    draw_btn(598, 8, 112, 48, "REC", 2,
             snap->recording ? C_RED : C_PANEL2,
             C_WHITE,
             snap->recording ? C_WHITE : C_BORDER);

    draw_btn(724, 8, 112, 48, "ARP", 2,
             snap->arp_on ? C_VIOLET : C_PANEL2,
             snap->arp_on ? C_BG : C_WHITE,
             snap->arp_on ? C_WHITE : C_BORDER);

    /* Right status / live toast */
    if (snap->toast_ticks > 0 && snap->toast[0] != '\0') {
        p4_gfx_fill_rect(856, 8, 408, 48, C_PANEL2);
        p4_gfx_rect(856, 8, 408, 48, C_AMBER);
        p4_gfx_text(872, 24, snap->toast, C_AMBER, C_PANEL2, 2);
    } else {
        char st[48];
        snprintf(st, sizeof(st), "DSP %4.1f%%  %s  %s",
                 ast->cpu_load_pct,
                 mst->connected ? "MIDI:OK" : "MIDI:--",
                 sdt->tape_recording ? "TAPE:REC" : (sdt->mounted ? "SD:OK" : "NO SD"));
        p4_gfx_text(862, 24, st, sdt->tape_recording ? C_RED : C_MUTED, C_PANEL, 2);
    }
}

static void hd_draw_tabs(const nova_ui_snapshot_t *snap)
{
    static const char *tabs[NOVA_NUM_PAGES] = { "1.MIX", "2.SEQ", "3.SYN", "4.FX", "5.SD", "6.SET" };
    p4_gfx_fill_rect(0, 634, 1280, 2, C_CYAN);
    for (int i = 0; i < NOVA_NUM_PAGES; i++) {
        int x0 = (i * 1280) / NOVA_NUM_PAGES;
        int x1 = ((i + 1) * 1280) / NOVA_NUM_PAGES;
        bool act = ((int)snap->page == i);
        draw_btn(x0, 636, x1 - x0, 84, tabs[i], 3,
                 act ? C_CYAN : C_PANEL,
                 act ? C_BG : C_WHITE,
                 act ? C_WHITE : C_BORDER);
    }
}

static void hd_draw_page_mix(const nova_ui_snapshot_t *snap)
{
    /* Top: 1232x132 Stereo Oscilloscope + XY Kaoss Filter Pad (y = 74..206) */
    const int ox = 24, oy = 74, ow = 1232, oh = 132;
    const int mid_y = oy + oh / 2;
    p4_gfx_fill_rect(ox, oy, ow, oh, C_PANEL);
    p4_gfx_rect(ox, oy, ow, oh, C_BORDER);
    p4_gfx_hline(ox + 2, mid_y, ow - 4, C_PANEL2);
    p4_gfx_text(ox + 14, oy + 8, "8-TRACK OSCILLOSCOPE  -  DRAG XY PAD: CUTOFF x RESO", C_MUTED, C_PANEL, 2);

    int prev_x = ox + 12, prev_y = mid_y;
    for (int i = 0; i < NOVA_SCOPE_LEN; i++) {
        int x = ox + 12 + (i * (ow - 24)) / (NOVA_SCOPE_LEN - 1);
        int y = mid_y - (int)(snap->scope[i] * 52 / 127);
        if (y < oy + 26) y = oy + 26;
        if (y > oy + oh - 8) y = oy + oh - 8;
        if (i > 0) {
            p4_gfx_line(prev_x, prev_y, x, y, C_CYAN);
            p4_gfx_line(prev_x, prev_y + 1, x, y + 1, C_CYAN);
        }
        prev_x = x; prev_y = y;
    }

    /* Bottom: 2 Columns x 4 Rows = ALL 8 Track Mixer Strips visible simultaneously! */
    for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
        int col_i = t / 4;
        int row_i = t % 4;
        int x0 = 16 + col_i * 632;
        int y  = 218 + row_i * 102;
        bool sel = (t == snap->active_track);
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        uint16_t row_bg = sel ? C_PANEL2 : C_BG;
        p4_gfx_fill_rect(x0, y, 616, 92, row_bg);
        p4_gfx_rect(x0, y, 616, 92, sel ? col : C_PANEL);

        char lbl[20];
        snprintf(lbl, sizeof(lbl), "%d:%.10s", t + 1, track_name(t));
        draw_btn(x0 + 8, y + 12, 174, 68, lbl, 2,
                 sel ? col : C_PANEL,
                 sel ? C_BG : col,
                 sel ? C_WHITE : C_BORDER);

        /* 312x58 Horizontal Volume Touch Slider + live peak bar */
        draw_bar(x0 + 190, y + 17, 312, 58, snap->tracks[t].volume, col, 14);
        int pk_w = (int)(snap->trk_peak[t] * 304.0f);
        if (pk_w > 304) pk_w = 304;
        if (pk_w > 4) p4_gfx_fill_rect(x0 + 192, y + 62, pk_w, 8, C_WHITE);

        draw_btn(x0 + 510, y + 12, 98, 68, snap->tracks[t].muted ? "MUTE" : "LIVE", 2,
                 snap->tracks[t].muted ? C_RED : C_GREEN,
                 snap->tracks[t].muted ? C_WHITE : C_BG,
                 C_WHITE);
    }
}

static void hd_draw_page_seq(const nova_ui_snapshot_t *snap)
{
    int bank_base = (snap->active_track >= 4) ? 4 : 0;

    /* Top bar: BANK A/B toggle + 4 Track selectors for active bank + GEN EUCLID */
    draw_btn(24, 76, 144, 48, bank_base ? "BANK B 5-8" : "BANK A 1-4", 2, C_AMBER, C_BG, C_WHITE);
    for (int i = 0; i < 4; i++) {
        int t = bank_base + i;
        bool sel = (t == snap->active_track);
        uint16_t col = track_color(t);
        draw_btn(180 + i * 172, 76, 162, 48, track_name(t), 2,
                 sel ? col : C_PANEL, sel ? C_BG : col, sel ? C_WHITE : C_BORDER);
    }
    draw_btn(876, 76, 380, 48, "GEN EUCLID PATTERN", 2, C_PANEL2, C_CYAN, C_CYAN);

    /* Active bank: 4 tracks x 16 giant touchable step pads (y = 138 + i*122) */
    for (int i = 0; i < 4; i++) {
        int t = bank_base + i;
        int y = 138 + i * 122;
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        bool sel = (t == snap->active_track);
        char tlbl[24];
        snprintf(tlbl, sizeof(tlbl), "T%d: %s", t + 1, track_name(t));
        p4_gfx_text(24, y, tlbl, sel ? C_WHITE : col, C_BG, 2);

        for (int s = 0; s < NOVA_NUM_STEPS; s++) {
            int sx = 24 + s * 77;
            int sy = y + 24;
            bool active = (snap->tracks[t].steps[s].note != 0);
            bool head   = (snap->playing && s == snap->cur_step);
            uint16_t fill = active ? col : ((s & 3) == 0 ? C_PANEL2 : C_PANEL);
            if (head) fill = active ? C_WHITE : C_AMBER;
            p4_gfx_fill_rect(sx, sy, 70, 84, fill);
            p4_gfx_rect(sx, sy, 70, 84, head ? C_WHITE : C_BORDER);
            if ((s & 3) == 0) p4_gfx_fill_rect(sx, sy - 5, 70, 3, col);
            char num[4];
            snprintf(num, sizeof(num), "%d", s + 1);
            p4_gfx_text(sx + 8, sy + 8, num, (active || head) ? C_BG : C_MUTED, fill, 2);
        }
    }
}

static void hd_draw_page_synth(const nova_ui_snapshot_t *snap)
{
    const nova_track_cfg_t *tc = &snap->tracks[snap->active_track];
    uint16_t col = track_color(snap->active_track);
    int bank_base = (snap->active_track >= 4) ? 4 : 0;

    /* Top BANK A/B toggle + 4 Track Selector Buttons for active bank (y = 76..124) */
    draw_btn(24, 76, 144, 48, bank_base ? "BANK B 5-8" : "BANK A 1-4", 2, C_AMBER, C_BG, C_WHITE);
    for (int i = 0; i < 4; i++) {
        int t = bank_base + i;
        bool sel = (t == snap->active_track);
        uint16_t tcol = track_color(t);
        char lbl[20];
        snprintf(lbl, sizeof(lbl), "%d: %s", t + 1, track_name(t));
        draw_btn(180 + i * 272, 76, 260, 48, lbl, 2,
                 sel ? tcol : C_PANEL, sel ? C_BG : tcol, sel ? C_WHITE : C_BORDER);
    }

    /* Voice Preset Selector Bar (y = 132..180): [ < PREV ] | 01/16: Korg Polysix | [ NEXT > ] */
    draw_btn(24, 132, 164, 48, "< PREV", 2, C_PANEL2, C_WHITE, col);
    char vbar[48];
    snprintf(vbar, sizeof(vbar), "VOICE %02u/16: %s",
             (unsigned)(tc->voice_idx & 15u) + 1u,
             nova_preset_get_name(snap->active_track, tc->voice_idx));
    draw_btn(200, 132, 880, 48, vbar, 2, C_PANEL, col, col);
    draw_btn(1092, 132, 164, 48, "NEXT >", 2, C_PANEL2, C_WHITE, col);

    /* Upper XY Pads (y = 188..330, h = 142) */
    /* ADSR Box: x = 24..632 */
    p4_gfx_fill_rect(24, 188, 608, 142, C_PANEL);
    p4_gfx_rect(24, 188, 608, 142, C_BORDER);
    p4_gfx_text(40, 198, "ADSR ENVELOPE  (DRAG: DECAY x SUSTAIN)", C_MUTED, C_PANEL, 2);
    int x0 = 48, y_bot = 316, y_top = 224;
    int xa = x0 + 24 + (int)(tc->attack * 120.0f);
    int xd = xa + 32 + (int)(tc->decay  * 150.0f);
    int ys = y_bot - (int)(tc->sustain * (float)(y_bot - y_top));
    int xs = xd + 96;
    int xr = xs + 32 + (int)(tc->release * 110.0f);
    if (xr > 612) xr = 612;
    for (int dy = 0; dy < 3; dy++) {
        p4_gfx_line(x0, y_bot - dy, xa, y_top - dy, col);
        p4_gfx_line(xa, y_top - dy, xd, ys - dy,    col);
        p4_gfx_line(xd, ys - dy,    xs, ys - dy,    col);
        p4_gfx_line(xs, ys - dy,    xr, y_bot - dy, col);
    }

    /* SVF Filter Box: x = 648..1256 */
    p4_gfx_fill_rect(648, 188, 608, 142, C_PANEL);
    p4_gfx_rect(648, 188, 608, 142, C_BORDER);
    p4_gfx_text(664, 198, "SVF FILTER  (DRAG: CUTOFF x RESONANCE)", C_MUTED, C_PANEL, 2);
    int fx = 696 + (int)(tc->cutoff * 420.0f);
    int fy_pk = 266 - (int)(tc->reso * 42.0f);
    for (int dy = 0; dy < 3; dy++) {
        p4_gfx_line(670, 266 - dy, fx - 32, 266 - dy, C_CYAN);
        p4_gfx_line(fx - 32, 266 - dy, fx, fy_pk - dy, C_CYAN);
        p4_gfx_line(fx, fy_pk - dy, fx + 72, 318 - dy, C_CYAN);
    }

    /* 4 Giant Horizontal Touch Sliders (y = 342 + i*72, bar x=210..1130, w=920, h=54) */
    static const char *labels[4] = { "SHAPE", "TIMBRE", "CUTOFF", "RESO" };
    const float vals[4] = { tc->shape, tc->timbre, tc->cutoff, tc->reso };
    const uint16_t cols[4] = { col, col, C_CYAN, C_AMBER };
    for (int i = 0; i < 4; i++) {
        int y = 342 + i * 72;
        p4_gfx_text(28, y + 16, labels[i], C_WHITE, C_BG, 3);
        draw_bar(210, y, 920, 54, vals[i], cols[i], 18);
        char pct[8];
        snprintf(pct, sizeof(pct), "%3d%%", (int)(vals[i] * 100.0f));
        p4_gfx_text(1152, y + 16, pct, cols[i], C_BG, 3);
    }
}

static void hd_draw_page_fx(const nova_ui_snapshot_t *snap)
{
    const uint16_t slot_cols[NOVA_FX_NUM_SLOTS] = {
        C_CYAN,                        /* 1: Filter / Pitch */
        C_GREEN,                       /* 2: Dynamics */
        C_AMBER,                       /* 3: Gain */
        C_VIOLET,                      /* 4: Modulation */
        p4_rgb565(56, 189, 248),       /* 5: Delay */
        p4_rgb565(45, 212, 191),       /* 6: Reverb */
    };

    const nova_fx_rack_snapshot_t *rk = &snap->fx_rack;
    uint8_t sel = (rk->selected_slot < NOVA_FX_NUM_SLOTS) ? rk->selected_slot : 0;

    int active_cnt = 0;
    for (int i = 0; i < NOVA_FX_NUM_SLOTS; i++) {
        if (rk->slots[i].enabled) active_cnt++;
    }

    p4_gfx_text(28, 72, "MODULAR SYNTH FX RACK  //  6-SLOT SIGNAL CHAIN", C_CYAN, C_BG, 2);
    char badge[24];
    snprintf(badge, sizeof(badge), "%d/6 ACTIVE", active_cnt);
    p4_gfx_text(1118, 72, badge, active_cnt > 0 ? C_GREEN : C_MUTED, C_BG, 2);

    /* ---- TOP SIGNAL-CHAIN RACK (y = 96..264, sleek 168px tall) ---- */
    /* IN jack on left */
    p4_gfx_fill_rect(10, 165, 32, 30, C_PANEL2);
    p4_gfx_rect(10, 165, 32, 30, C_CYAN);
    p4_gfx_text(15, 173, "IN", C_CYAN, C_PANEL2, 2);
    p4_gfx_fill_rect(42, 178, 10, 4, C_CYAN);

    for (int i = 0; i < NOVA_FX_NUM_SLOTS; i++) {
        const nova_fx_slot_state_t *st = &rk->slots[i];
        const nova_fx_slot_meta_t  *mt = nova_fx_rack_get_meta((uint8_t)i);
        uint16_t col = slot_cols[i];
        bool is_sel  = (i == sel);
        int x = 52 + i * 198;
        int y = 96;
        int w = 180;
        int h = 168;

        /* Patch cable connector to next slot */
        if (i < NOVA_FX_NUM_SLOTS - 1) {
            uint16_t cable_col = st->enabled ? col : C_BORDER;
            p4_gfx_fill_rect(x + w, 178, 18, 4, cable_col);
            p4_gfx_fill_rect(x + w + 12, 174, 4, 12, cable_col);
        }

        /* Module card body */
        uint16_t bg = is_sel ? C_PANEL2 : C_PANEL;
        p4_gfx_fill_rect(x, y, w, h, bg);
        p4_gfx_fill_rect(x, y, w, 7, st->enabled ? col : C_BORDER);
        p4_gfx_rect(x, y, w, h, is_sel ? C_WHITE : (st->enabled ? col : C_BORDER));
        if (is_sel) {
            p4_gfx_rect(x + 1, y + 1, w - 2, h - 2, col);
        }

        /* Slot number + category */
        char hdr[20];
        snprintf(hdr, sizeof(hdr), "%02d %s", i + 1, mt->slot_short);
        p4_gfx_text(x + 10, y + 14, hdr, st->enabled ? col : C_MUTED, bg, 2);

        /* Active effect type name */
        const char *tname = mt->type_names[st->type < NOVA_FX_NUM_TYPES ? st->type : 0];
        p4_gfx_text(x + 10, y + 40, tname, st->enabled ? C_WHITE : C_MUTED, bg, 2);

        /* Mini 4-bar visual parameter telemetry (P1..P4) */
        for (int p = 0; p < NOVA_FX_NUM_PARAMS; p++) {
            int bx = x + 14 + p * 40;
            int by = y + 70;
            int bh = 46;
            int fill = (int)(st->p[p] * (float)(bh - 4));
            if (fill < 2) fill = 2;
            p4_gfx_fill_rect(bx, by, 26, bh, C_BG);
            p4_gfx_rect(bx, by, 26, bh, C_BORDER);
            p4_gfx_fill_rect(bx + 2, by + bh - 2 - fill, 22, fill, st->enabled ? col : C_MUTED);
        }

        /* Tactile ON / BYPASS toggle pill */
        draw_btn(x + 12, y + 124, w - 24, 34,
                 st->enabled ? "ACTIVE" : "BYPASS", 2,
                 st->enabled ? col : C_BG,
                 st->enabled ? C_BG : C_MUTED,
                 st->enabled ? C_WHITE : C_BORDER);
    }

    /* OUT jack on right */
    p4_gfx_fill_rect(1222, 178, 10, 4, C_GREEN);
    p4_gfx_fill_rect(1232, 165, 38, 30, C_PANEL2);
    p4_gfx_rect(1232, 165, 38, 30, C_GREEN);
    p4_gfx_text(1235, 173, "OUT", C_GREEN, C_PANEL2, 2);

    /* ---- BOTTOM SELECTED-MODULE INSPECTOR (y = 274..622) ---- */
    const nova_fx_slot_state_t *sst = &rk->slots[sel];
    const nova_fx_slot_meta_t  *smt = nova_fx_rack_get_meta(sel);
    uint16_t scol = slot_cols[sel];

    p4_gfx_fill_rect(24, 274, 1232, 348, C_PANEL);
    p4_gfx_rect(24, 274, 1232, 348, scol);
    p4_gfx_fill_rect(24, 274, 1232, 6, sst->enabled ? scol : C_BORDER);

    /* Inspector Header: Slot Title + ON/OFF Pill */
    char title[48];
    snprintf(title, sizeof(title), "SLOT %02d // %s  (8 FX TYPES)", sel + 1, smt->slot_title);
    p4_gfx_text(44, 294, title, scol, C_PANEL, 2);

    draw_btn(1044, 286, 192, 36,
             sst->enabled ? "SLOT: ON" : "SLOT: OFF", 2,
             sst->enabled ? C_GREEN : C_RED,
             C_BG, C_WHITE);

    /* 2x4 Effect Type Selector Grid (all 8 types visible at once!) */
    for (int t = 0; t < NOVA_FX_NUM_TYPES; t++) {
        int row = t / 4;
        int col_i = t % 4;
        bool tsel = (sst->type == t);
        int tx = 44 + col_i * 300;
        int ty = 330 + row * 44;
        draw_btn(tx, ty, 280, 38,
                 smt->type_names[t], 2,
                 tsel ? scol : C_PANEL2,
                 tsel ? C_BG : C_WHITE,
                 tsel ? C_WHITE : C_BORDER);
    }

    /* 4 Hardware-Aligned Encoder Parameter Cards (y = 424..592, directly above physical ENC 1..4!) */
    uint8_t cur_type = (sst->type < NOVA_FX_NUM_TYPES) ? sst->type : 0;
    for (int p = 0; p < NOVA_FX_NUM_PARAMS; p++) {
        int px = 44 + p * 300;
        int py = 424;
        int pw = 280;
        int ph = 166;

        p4_gfx_fill_rect(px, py, pw, ph, C_BG);
        p4_gfx_rect(px, py, pw, ph, sst->enabled ? scol : C_BORDER);

        /* Hardware Encoder badge */
        char enc_lbl[12];
        snprintf(enc_lbl, sizeof(enc_lbl), "ENC %d", p + 1);
        p4_gfx_fill_rect(px + 12, py + 10, 76, 26, sst->enabled ? scol : C_PANEL2);
        p4_gfx_text(px + 20, py + 15, enc_lbl, sst->enabled ? C_BG : C_MUTED,
                    sst->enabled ? scol : C_PANEL2, 2);

        /* Parameter Name */
        p4_gfx_text(px + 100, py + 15, smt->param_names[cur_type][p], C_WHITE, C_BG, 2);

        /* Big Formatted Value Readout */
        char val_s[16];
        nova_fx_rack_format_param(sel, cur_type, (uint8_t)p, sst->p[p], val_s, sizeof(val_s));
        p4_gfx_text(px + 24, py + 52, val_s, sst->enabled ? scol : C_MUTED, C_BG, 4);

        /* Touch-Draggable Synth Parameter Bar */
        draw_bar(px + 16, py + 108, pw - 32, 46, sst->p[p],
                 sst->enabled ? scol : C_MUTED, 16);
    }

    /* Hardware Encoder Shortcut Legend */
    p4_gfx_text(44, 598,
                "ENC 1-4: TURN PARAMS   |   TAP SLOT: SELECT / ON-OFF   |   TAP ANY OF 8 FX TYPES",
                C_MUTED, C_PANEL, 2);
}

static void hd_draw_page_sd(const nova_ui_snapshot_t *snap, const p4_sd_status_t *sdt)
{
    char line[48];
    /* Left SD Info Card */
    p4_gfx_fill_rect(24, 84, 604, 216, C_PANEL);
    p4_gfx_rect(24, 84, 604, 216, sdt->mounted ? C_GREEN : C_RED);
    p4_gfx_text(44, 102, "MICROSD STUDIO", C_GREEN, C_PANEL, 3);
    if (sdt->mounted) {
        snprintf(line, sizeof(line), "FREE SPACE: %lu MB", (unsigned long)sdt->free_mb);
        p4_gfx_text(44, 158, line, C_WHITE, C_PANEL, 2);
        snprintf(line, sizeof(line), "WAV SAMPLES: %d   DRUMS: %d", snap->num_sd_samples, snap->num_sd_drums);
        p4_gfx_text(44, 202, line, C_CYAN, C_PANEL, 2);
    } else {
        p4_gfx_text(44, 158, "NO MICROSD DETECTED", C_AMBER, C_PANEL, 2);
        p4_gfx_text(44, 202, "INSERT FAT32 CARD & REBOOT", C_MUTED, C_PANEL, 2);
    }

    /* Right Tape Recorder Card (touchable!) */
    p4_gfx_fill_rect(652, 84, 604, 216, C_PANEL);
    p4_gfx_rect(652, 84, 604, 216, sdt->tape_recording ? C_RED : C_CYAN);
    p4_gfx_text(672, 102, "DIRECT-TO-SD TAPE", sdt->tape_recording ? C_RED : C_CYAN, C_PANEL, 3);
    if (sdt->tape_recording) {
        snprintf(line, sizeof(line), "REC %02lu:%02lu  48KHZ STEREO WAV",
                 (unsigned long)(sdt->tape_seconds / 60u), (unsigned long)(sdt->tape_seconds % 60u));
        p4_gfx_text(672, 158, line, C_WHITE, C_PANEL, 2);
        draw_btn(672, 206, 564, 72, "STOP TAPE RECORDING", 3, C_RED, C_WHITE, C_WHITE);
    } else {
        p4_gfx_text(672, 158, "48KHZ 16-BIT STEREO WAV CAPTURE", C_MUTED, C_PANEL, 2);
        draw_btn(672, 206, 564, 72, "START TAPE RECORDING", 3, C_PANEL2, C_CYAN, C_CYAN);
    }

    /* Project Slots + SAVE / LOAD Buttons */
    p4_gfx_text(28, 332, "PROJECT SLOTS (1-8)", C_WHITE, C_BG, 3);
    draw_btn(736, 320, 250, 58, "SAVE TO SD", 2, C_GREEN, C_BG, C_WHITE);
    draw_btn(1006, 320, 250, 58, "LOAD FROM SD", 2, C_CYAN, C_BG, C_WHITE);

    for (int i = 0; i < 8; i++) {
        bool sel = (i == snap->project_slot);
        char num[12];
        snprintf(num, sizeof(num), "SLOT %d", i + 1);
        draw_btn(24 + i * 154, 404, 142, 198, num, 2,
                 sel ? C_CYAN : C_PANEL,
                 sel ? C_BG : C_WHITE,
                 sel ? C_WHITE : C_BORDER);
    }
}

static p4_ota_slot_info_t s_ota_slots[P4_OTA_MAX_SLOTS];
static size_t             s_ota_slot_cnt = 0;
static p4_ota_sd_entry_t  s_sd_fws[P4_OTA_SD_MAX_BINS];
static size_t             s_sd_fw_cnt = 0;
static bool               s_sd_tab = false;
static size_t             s_sd_page = 0;

static void sd_flash_progress_cb(uint32_t done, uint32_t total, void *ctx)
{
    const char *name = (const char *)ctx;
    int pct = (total > 0) ? (int)((done * 100u) / total) : 0;
    p4_gfx_fill_rect(260, 260, 760, 200, C_PANEL);
    p4_gfx_rect(260, 260, 760, 200, C_CYAN);
    char hdr[64];
    snprintf(hdr, sizeof(hdr), "LOADING %.24s -> SD_SLOT", name ? name : "SYNTH");
    p4_gfx_text(290, 290, hdr, C_CYAN, C_PANEL, 2);
    char sub[48];
    snprintf(sub, sizeof(sub), "%3d%%  (%lu / %lu KB)", pct,
             (unsigned long)(done / 1024u), (unsigned long)(total / 1024u));
    p4_gfx_text(290, 330, sub, C_WHITE, C_PANEL, 2);
    draw_bar(290, 376, 700, 48, (float)pct / 100.0f, C_GREEN, 20);
    p4_display_present();
}

static void hd_draw_page_set(const nova_ui_snapshot_t *snap, const p4_audio_stats_t *ast,
                             const p4_usb_midi_status_t *mst)
{
    if (s_ota_slot_cnt == 0) {
        s_ota_slot_cnt = p4_ota_list_slots(s_ota_slots, P4_OTA_MAX_SLOTS);
    }

    p4_gfx_text(28, 78, "GLOBAL SYSTEM SETTINGS  |  DRAG SLIDERS OR TAP", C_CYAN, C_BG, 2);

    /* Left Column (x = 24..790): 4 Giant Global Sliders */
    const float swing_norm = snap->swing / 0.50f;
    static const char *s_lbl[4] = { "SCREEN BRIGHTNESS", "MASTER VOLUME", "OUTPUT GAIN BOOST", "GLOBAL SWING" };
    const float s_val[4] = { snap->brightness, snap->master_vol, snap->master_gain, swing_norm };
    const uint16_t s_col[4] = { C_AMBER, C_GREEN, C_CYAN, C_VIOLET };
    char val_s[20];
    for (int i = 0; i < 4; i++) {
        int y = 114 + i * 126;
        p4_gfx_text(28, y, s_lbl[i], C_WHITE, C_BG, 2);
        if (i == 2) {
            snprintf(val_s, sizeof(val_s), "%3.1fx", 1.0f + snap->master_gain * 4.0f);
        } else if (i == 3) {
            snprintf(val_s, sizeof(val_s), "%2d%%", (int)(snap->swing * 100.0f));
        } else {
            snprintf(val_s, sizeof(val_s), "%3d%%", (int)(s_val[i] * 100.0f));
        }
        p4_gfx_text(696, y, val_s, s_col[i], C_BG, 2);
        draw_bar(28, y + 28, 756, 66, s_val[i], s_col[i], 20);
    }

    /* Right Column (x = 812..1256): Hardware Toggles, Actions, OTA Launcher & Telemetry */
    draw_btn(812, 114, 214, 68,
             snap->speaker_pa ? "SPK PA: ON" : "SPK PA: OFF", 2,
             snap->speaker_pa ? C_GREEN : C_PANEL2,
             snap->speaker_pa ? C_BG : C_AMBER,
             snap->speaker_pa ? C_WHITE : C_AMBER);

    draw_btn(1042, 114, 214, 68,
             snap->link_enabled ? "LINK: SYNC" : "LINK: OFF", 2,
             snap->link_enabled ? C_VIOLET : C_PANEL2,
             C_WHITE,
             snap->link_enabled ? C_WHITE : C_BORDER);

    draw_btn(812,  196, 140, 68, "SAVE CFG", 2, C_CYAN,  C_BG,    C_WHITE);
    draw_btn(964,  196, 140, 68, "PANIC",    2, C_AMBER, C_BG,    C_WHITE);
    draw_btn(1116, 196, 140, 68, "REBOOT",   2, C_RED,   C_WHITE, C_WHITE);

    /* Multi-Slot OTA + microSD Synth Switcher */
    p4_gfx_fill_rect(812, 278, 444, 214, C_PANEL);
    p4_gfx_rect(812, 278, 444, 214, C_BORDER);
    draw_btn(822, 284, 134, 30, "FLASH OTA", 1,
             !s_sd_tab ? C_CYAN : C_PANEL2, !s_sd_tab ? C_BG : C_MUTED, C_BORDER);
    draw_btn(962, 284, 154, 30, "SD FIRMWARES", 1,
             s_sd_tab ? C_AMBER : C_PANEL2, s_sd_tab ? C_BG : C_MUTED, C_BORDER);
    if (s_sd_tab) {
        draw_btn(1124, 284, 56, 30, "PREV", 1, C_PANEL2, C_WHITE, C_BORDER);
        draw_btn(1186, 284, 58, 30, "NEXT", 1, C_PANEL2, C_WHITE, C_BORDER);
        if (s_sd_fw_cnt == 0) {
            p4_gfx_text(828, 344, "NO .BIN IN /sdcard/firmwares", C_MUTED, C_PANEL, 2);
            p4_gfx_text(828, 374, "DROP P4 .BIN FILES ON SD", C_MUTED, C_PANEL, 1);
        } else {
            for (size_t row = 0; row < 3; row++) {
                size_t idx = s_sd_page * 3u + row;
                int by = 322 + (int)row * 54;
                if (idx >= s_sd_fw_cnt) break;
                char lbl[40];
                bool run = s_sd_fws[idx].running;
                bool cached = (s_sd_fws[idx].cached_slot >= 0);
                snprintf(lbl, sizeof(lbl), "%.16s %s", s_sd_fws[idx].app_name,
                         run ? "[RUN]" : (cached ? "[FAST]" : "[SD]"));
                draw_btn(824, by, 420, 44, lbl, 2,
                         run ? C_CYAN : (cached ? C_GREEN : C_PANEL2),
                         (run || cached) ? C_BG : C_WHITE,
                         run ? C_WHITE : C_BORDER);
            }
        }
    } else {
        for (size_t i = 0; i < P4_OTA_MAX_SLOTS; i++) {
            int by = 322 + (int)i * 54;
            char lbl[36];
            bool valid = (i < s_ota_slot_cnt && s_ota_slots[i].valid);
            bool run   = (valid && s_ota_slots[i].running);
            if (valid) {
                snprintf(lbl, sizeof(lbl), "%s: %.16s%s", s_ota_slots[i].label,
                         s_ota_slots[i].app_name, run ? " *" : "");
            } else {
                snprintf(lbl, sizeof(lbl), "ota_%u: (empty)", (unsigned)i);
            }
            draw_btn(824, by, 420, 44, lbl, 2,
                     run ? C_CYAN : (valid ? C_PANEL2 : C_BG),
                     run ? C_BG : (valid ? C_WHITE : C_MUTED),
                     run ? C_WHITE : C_BORDER);
        }
    }

    /* Live System Telemetry Card (powered by Layer 1 p4_profiler) */
    p4_gfx_fill_rect(812, 504, 444, 114, C_PANEL);
    p4_gfx_rect(812, 504, 444, 114, C_BORDER);
    char tline[64];
    snprintf(tline, sizeof(tline), "DSP:%4.1f%% PK:%4.1f%% XR:%lu",
             ast->cpu_load_pct, ast->cpu_peak_pct, (unsigned long)ast->xruns);
    p4_gfx_text(824, 514, tline, C_GREEN, C_PANEL, 2);
    p4_gfx_text(824, 544, snap->prof_hud, C_AMBER, C_PANEL, 1);
    snprintf(tline, sizeof(tline), "MIDI: %.22s", mst->connected ? mst->product_name : "Disconnected");
    p4_gfx_text(824, 566, tline, C_WHITE, C_PANEL, 2);
    p4_gfx_text(824, 594, "WEB: http://p4-synth.local", C_CYAN, C_PANEL, 1);
}

/* ============================================================================
 * Compact 240x240 Renderer (WebUI Virtual Display fallback)
 * ============================================================================ */
static void sm_draw_header(const nova_ui_snapshot_t *snap, const p4_sd_status_t *sdt)
{
    p4_gfx_fill_rect(0, 0, 240, 24, C_PANEL);
    p4_gfx_hline(0, 24, 240, C_CYAN);

    static const char *pg_names[NOVA_NUM_PAGES] = { "MIX", "SEQ", "SYN", "FX", "SD", "SET" };
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "NOVA:%s", pg_names[snap->page % NOVA_NUM_PAGES]);
    p4_gfx_text(6, 8, hdr, C_CYAN, C_PANEL, 1);

    snprintf(hdr, sizeof(hdr), "%3.0fBPM", snap->bpm);
    p4_gfx_text(74, 8, hdr, C_WHITE, C_PANEL, 1);

    if (snap->playing) p4_gfx_fill_rect(120, 7, 10, 10, C_GREEN);
    else               p4_gfx_rect(120, 7, 10, 10, C_MUTED);
    if (snap->recording) p4_gfx_fill_rect(134, 7, 10, 10, C_RED);

    if (sdt->tape_recording) {
        snprintf(hdr, sizeof(hdr), "REC%02luS", (unsigned long)sdt->tape_seconds);
        p4_gfx_text(152, 8, hdr, C_RED, C_PANEL, 1);
    } else if (sdt->mounted) {
        p4_gfx_text(168, 8, "SD:OK", C_GREEN, C_PANEL, 1);
    } else {
        p4_gfx_text(168, 8, "NO SD", C_MUTED, C_PANEL, 1);
    }
}

static void sm_draw_footer(const nova_ui_snapshot_t *snap)
{
    static const char *tab_names[NOVA_NUM_PAGES] = { "MIX", "SEQ", "SYN", "FX", "SD", "SET" };
    p4_gfx_hline(0, 215, 240, C_CYAN);
    for (int i = 0; i < NOVA_NUM_PAGES; i++) {
        bool act = ((int)snap->page == i);
        draw_btn(i * 40, 216, 40, 24, tab_names[i], 1,
                 act ? C_CYAN : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER);
    }
    if (snap->toast_ticks > 0 && snap->toast[0] != '\0') {
        p4_gfx_fill_rect(120, 2, 118, 20, C_PANEL);
        p4_gfx_text(122, 8, snap->toast, C_AMBER, C_PANEL, 1);
    }
}

static void sm_draw_page_mix(const nova_ui_snapshot_t *snap)
{
    p4_gfx_fill_rect(6, 30, 228, 72, C_PANEL);
    p4_gfx_rect(6, 30, 228, 72, C_BORDER);
    p4_gfx_hline(7, 66, 226, C_PANEL2);
    int prev_x = 10, prev_y = 66;
    for (int i = 0; i < NOVA_SCOPE_LEN; i++) {
        int x = 10 + (i * 220) / NOVA_SCOPE_LEN;
        int y = 66 - (int)(snap->scope[i] * 30 / 127);
        if (y < 33) y = 33;
        if (y > 99) y = 99;
        if (i > 0) p4_gfx_line(prev_x, prev_y, x, y, C_CYAN);
        prev_x = x; prev_y = y;
    }
    int bank_base = (snap->active_track >= 4) ? 4 : 0;
    for (int i = 0; i < 4; i++) {
        int t = bank_base + i;
        int y = 110 + i * 25;
        bool sel = (t == snap->active_track);
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        if (sel) p4_gfx_fill_rect(4, y - 2, 232, 22, C_PANEL2);
        char lbl[16]; snprintf(lbl, sizeof(lbl), "%d:%-7s", t + 1, track_name(t));
        p4_gfx_text(8, y + 4, lbl, sel ? C_WHITE : col, sel ? C_PANEL2 : C_BG, 1);
        draw_bar(72, y + 3, 122, 12, snap->tracks[t].volume, col, 4);
        p4_gfx_text(200, y + 4, snap->tracks[t].muted ? "MUTE" : "LIVE",
                    snap->tracks[t].muted ? C_RED : C_GREEN, sel ? C_PANEL2 : C_BG, 1);
    }
}

static void sm_draw_page_seq(const nova_ui_snapshot_t *snap)
{
    char title[36];
    snprintf(title, sizeof(title), "STEP %02u/16  TRK:%s", (unsigned)snap->cur_step + 1, track_name(snap->active_track));
    p4_gfx_text(8, 32, title, C_WHITE, C_BG, 1);
    int bank_base = (snap->active_track >= 4) ? 4 : 0;
    for (int i = 0; i < 4; i++) {
        int t = bank_base + i;
        int y = 50 + i * 38;
        uint16_t col = snap->tracks[t].muted ? C_MUTED : track_color(t);
        p4_gfx_text(8, y, track_name(t), (t == snap->active_track) ? C_WHITE : col, C_BG, 1);
        for (int s = 0; s < NOVA_NUM_STEPS; s++) {
            int sx = 8 + s * 14, sy = y + 11;
            bool active = (snap->tracks[t].steps[s].note != 0);
            bool head   = (snap->playing && s == snap->cur_step);
            uint16_t fill = head ? (active ? C_WHITE : C_BORDER) : (active ? col : C_PANEL);
            p4_gfx_fill_rect(sx, sy, 12, 18, fill);
        }
    }
    draw_btn(8, 198, 224, 16, "TAP STEPS | [GEN EUCLID]", 1, C_PANEL, C_CYAN, C_CYAN);
}

static void sm_draw_page_synth(const nova_ui_snapshot_t *snap)
{
    const nova_track_cfg_t *tc = &snap->tracks[snap->active_track];
    uint16_t col = track_color(snap->active_track);
    char hdr[36]; snprintf(hdr, sizeof(hdr), "T%d:%02u %s", (int)snap->active_track + 1,
                           (unsigned)(tc->voice_idx & 15u) + 1u,
                           nova_preset_get_name(snap->active_track, tc->voice_idx));
    p4_gfx_text(8, 32, hdr, col, C_BG, 1);
    p4_gfx_fill_rect(8, 48, 132, 64, C_PANEL); p4_gfx_rect(8, 48, 132, 64, C_BORDER);
    p4_gfx_fill_rect(148, 48, 84, 64, C_PANEL); p4_gfx_rect(148, 48, 84, 64, C_BORDER);
    p4_gfx_text(8, 122, "SHAPE",  C_MUTED, C_BG, 1); draw_bar(56, 120, 174, 12, tc->shape,  col, 4);
    p4_gfx_text(8, 140, "TIMBRE", C_MUTED, C_BG, 1); draw_bar(56, 138, 174, 12, tc->timbre, col, 4);
    p4_gfx_text(8, 158, "CUTOFF", C_MUTED, C_BG, 1); draw_bar(56, 156, 174, 12, tc->cutoff, C_CYAN, 4);
    p4_gfx_text(8, 176, "RESO",   C_MUTED, C_BG, 1); draw_bar(56, 174, 174, 12, tc->reso,   C_AMBER, 4);
}

static void sm_draw_page_fx(const nova_ui_snapshot_t *snap)
{
    p4_gfx_text(8, 34, "MASTER PSRAM STEREO FX", C_CYAN, C_BG, 1);
    p4_gfx_text(8, 58,  "DELAY MIX", C_WHITE, C_BG, 1); draw_bar(8, 70,  224, 16, snap->delay_mix,        C_CYAN, 4);
    p4_gfx_text(8, 96,  "DELAY FB",  C_WHITE, C_BG, 1); draw_bar(8, 108, 224, 16, snap->delay_fb / 0.85f, C_VIOLET, 4);
    p4_gfx_text(8, 134, "REVERB",    C_WHITE, C_BG, 1); draw_bar(8, 146, 224, 16, snap->reverb_mix,       C_GREEN, 4);
    p4_gfx_text(8, 172, "BUS DRIVE", C_WHITE, C_BG, 1); draw_bar(8, 184, 224, 16, snap->drive,            C_AMBER, 4);
}

static void sm_draw_page_sd(const nova_ui_snapshot_t *snap, const p4_sd_status_t *sdt)
{
    p4_gfx_text(8, 32, "MICROSD STUDIO", C_GREEN, C_BG, 1);
    p4_gfx_fill_rect(8, 46, 224, 46, C_PANEL); p4_gfx_rect(8, 46, 224, 46, sdt->mounted ? C_GREEN : C_RED);
    p4_gfx_fill_rect(8, 100, 224, 48, C_PANEL); p4_gfx_rect(8, 100, 224, 48, sdt->tape_recording ? C_RED : C_BORDER);
    p4_gfx_text(14, 108, sdt->tape_recording ? "TAPE RECORDING..." : "DIRECT-TO-SD TAPE", C_CYAN, C_PANEL, 1);
    draw_btn(142, 152, 42, 16, "SAVE", 1, C_PANEL, C_GREEN, C_GREEN);
    draw_btn(190, 152, 42, 16, "LOAD", 1, C_PANEL, C_CYAN, C_CYAN);
    for (int i = 0; i < 8; i++) {
        bool sel = (i == snap->project_slot);
        char num[4]; snprintf(num, sizeof(num), "%d", i + 1);
        draw_btn(8 + i * 28, 174, 24, 28, num, 1, sel ? C_CYAN : C_PANEL, sel ? C_BG : C_WHITE, sel ? C_WHITE : C_BORDER);
    }
}

void nova_ui_render(const nova_ui_snapshot_t *snap,
                    const p4_audio_stats_t *ast,
                    const p4_usb_midi_status_t *mst,
                    const p4_sd_status_t *sdt)
{
    static int s_prev_page = -1;
    static nova_ui_snapshot_t s_prev_snap;
    static bool s_has_prev = false;
    static uint32_t s_frame_cnt = 0;
    const bool is_hd = (p4_display_width() >= 1000);
    s_frame_cnt++;

    /* Retained dirty-widget skip for static HD pages (SYNTH, FX, SD, SET):
     * skips redundant full-page PSRAM repaints when no parameter/toast changed,
     * refreshing header/telemetry at ~3 Hz (every 10th frame) instead of 30 Hz. */
    if (is_hd && s_has_prev && s_prev_page == (int)snap->page &&
        snap->page != NOVA_PAGE_MIX && snap->page != NOVA_PAGE_SEQ) {
        bool changed = (snap->active_track != s_prev_snap.active_track) ||
                       (snap->playing != s_prev_snap.playing) ||
                       (snap->recording != s_prev_snap.recording) ||
                       (snap->arp_on != s_prev_snap.arp_on) ||
                       (snap->bpm != s_prev_snap.bpm) ||
                       (snap->swing != s_prev_snap.swing) ||
                       (snap->delay_mix != s_prev_snap.delay_mix) ||
                       (snap->delay_fb != s_prev_snap.delay_fb) ||
                       (snap->reverb_mix != s_prev_snap.reverb_mix) ||
                       (snap->drive != s_prev_snap.drive) ||
                       (snap->brightness != s_prev_snap.brightness) ||
                       (snap->master_vol != s_prev_snap.master_vol) ||
                       (snap->master_gain != s_prev_snap.master_gain) ||
                       (snap->speaker_pa != s_prev_snap.speaker_pa) ||
                       (snap->project_slot != s_prev_snap.project_slot) ||
                       (snap->toast_ticks != s_prev_snap.toast_ticks) ||
                       (memcmp(&snap->tracks[snap->active_track],
                               &s_prev_snap.tracks[snap->active_track],
                               sizeof(nova_track_cfg_t)) != 0) ||
                       (memcmp(&snap->fx_rack,
                               &s_prev_snap.fx_rack,
                               sizeof(nova_fx_rack_snapshot_t)) != 0);
        if (!changed) {
            if ((s_frame_cnt % 10U) == 0U) {
                hd_draw_header(snap, ast, mst, sdt);
                if (snap->page == NOVA_PAGE_SET) hd_draw_page_set(snap, ast, mst);
                if (snap->page == NOVA_PAGE_SD)  hd_draw_page_sd(snap, sdt);
            }
            return;
        }
    }
    s_prev_snap = *snap;
    s_has_prev = true;

    if (is_hd) {
        if (s_prev_page != (int)snap->page) {
            p4_gfx_fill_rect(0, 65, 1280, 569, C_BG);
            s_prev_page = (int)snap->page;
        }
        hd_draw_header(snap, ast, mst, sdt);
        switch (snap->page) {
        case NOVA_PAGE_MIX:   hd_draw_page_mix(snap);      break;
        case NOVA_PAGE_SEQ:   hd_draw_page_seq(snap);      break;
        case NOVA_PAGE_SYNTH: hd_draw_page_synth(snap);    break;
        case NOVA_PAGE_FX:    hd_draw_page_fx(snap);            break;
        case NOVA_PAGE_SD:    hd_draw_page_sd(snap, sdt);       break;
        case NOVA_PAGE_SET:   hd_draw_page_set(snap, ast, mst); break;
        default:              hd_draw_page_mix(snap);           break;
        }
        hd_draw_tabs(snap);
        return;
    }

    if (s_prev_page != (int)snap->page) {
        p4_gfx_fill_rect(0, 25, 240, 190, C_BG);
        s_prev_page = (int)snap->page;
    }
    sm_draw_header(snap, sdt);
    switch (snap->page) {
    case NOVA_PAGE_MIX:   sm_draw_page_mix(snap);      break;
    case NOVA_PAGE_SEQ:   sm_draw_page_seq(snap);      break;
    case NOVA_PAGE_SYNTH: sm_draw_page_synth(snap);    break;
    case NOVA_PAGE_FX:    sm_draw_page_fx(snap);       break;
    case NOVA_PAGE_SD:    sm_draw_page_sd(snap, sdt);  break;
    case NOVA_PAGE_SET:
        p4_gfx_text(8, 34, "GLOBAL SETTINGS", C_CYAN, C_BG, 1);
        p4_gfx_text(8, 56, "BRIGHTNESS", C_WHITE, C_BG, 1); draw_bar(8, 68, 224, 14, snap->brightness,  C_AMBER, 4);
        p4_gfx_text(8, 92, "MASTER VOL", C_WHITE, C_BG, 1); draw_bar(8, 104, 224, 14, snap->master_vol, C_GREEN, 4);
        p4_gfx_text(8, 128,"GAIN BOOST", C_WHITE, C_BG, 1); draw_bar(8, 140, 224, 14, snap->master_gain,C_CYAN,  4);
        draw_btn(8, 166, 108, 22, snap->speaker_pa ? "SPK:ON" : "SPK:OFF", 1, snap->speaker_pa ? C_GREEN : C_PANEL, snap->speaker_pa ? C_BG : C_AMBER, C_BORDER);
        draw_btn(124, 166, 108, 22, "SAVE CFG", 1, C_CYAN, C_BG, C_WHITE);
        break;
    default:              sm_draw_page_mix(snap);      break;
    }
    sm_draw_footer(snap);
}

/* ============================================================================
 * Pointer-Captured Touch Controller (1:1 Native 1280x720 + 240x240 Virtual)
 * ============================================================================ */
typedef enum {
    DRAG_NONE = 0,
    DRAG_SLIDER,
    DRAG_XY_FILTER,
    DRAG_XY_ADSR,
    DRAG_BPM,
    DRAG_FX_PARAM,
} touch_drag_mode_t;

static touch_drag_mode_t s_drag_mode = DRAG_NONE;
static uint8_t           s_drag_ptr  = 0;
static uint16_t          s_drag_ctrl = 0;
static uint8_t           s_drag_fx_slot  = 0;
static uint8_t           s_drag_fx_param = 0;
static int16_t           s_drag_x0   = 0;
static int16_t           s_drag_w    = 1;
static int16_t           s_drag_y0   = 0;
static int16_t           s_drag_h    = 1;

static void apply_drag(const p4_touch_event_t *ev)
{
    if (s_drag_mode == DRAG_SLIDER) {
        p4_ctrl_set_value(s_drag_ctrl, p4_touch_slider_norm(ev->x, s_drag_x0, s_drag_w), P4_CTRL_SRC_HARDWARE);
    } else if (s_drag_mode == DRAG_XY_FILTER) {
        p4_ctrl_set_value(NOVA_CTRL_CUTOFF, p4_touch_slider_norm(ev->x, s_drag_x0, s_drag_w), P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_RESO, 1.0f - p4_touch_slider_norm(ev->y, s_drag_y0, s_drag_h), P4_CTRL_SRC_HARDWARE);
    } else if (s_drag_mode == DRAG_XY_ADSR) {
        p4_ctrl_set_value(NOVA_CTRL_DECAY, p4_touch_slider_norm(ev->x, s_drag_x0, s_drag_w), P4_CTRL_SRC_HARDWARE);
        p4_ctrl_set_value(NOVA_CTRL_SUSTAIN, 1.0f - p4_touch_slider_norm(ev->y, s_drag_y0, s_drag_h), P4_CTRL_SRC_HARDWARE);
    } else if (s_drag_mode == DRAG_BPM) {
        p4_ctrl_set_value(NOVA_CTRL_BPM, p4_touch_slider_norm(ev->x, s_drag_x0, s_drag_w), P4_CTRL_SRC_HARDWARE);
    } else if (s_drag_mode == DRAG_FX_PARAM) {
        nova_fx_rack_set_param(s_drag_fx_slot, s_drag_fx_param,
                               p4_touch_slider_norm(ev->x, s_drag_x0, s_drag_w));
    }
}

static void handle_touch_hd(const p4_touch_event_t *ev, nova_page_t page)
{
    if (ev->type == P4_TOUCH_DOWN) {
        s_drag_mode = DRAG_NONE;
        s_drag_ptr  = ev->pointer_id;

        /* Bottom 6-Tab Bar (y = 632..719) — instant switch on press */
        if (ev->y >= 632) {
            int tab = (ev->x * NOVA_NUM_PAGES) / 1280;
            if (tab >= 0 && tab < NOVA_NUM_PAGES) {
                p4_ctrl_set_value((uint16_t)(NOVA_CTRL_PG_MIX + tab), 1.0f, P4_CTRL_SRC_HARDWARE);
            }
            return;
        }

        /* Header Bar (y = 0..64) */
        if (ev->y < 64) {
            if (p4_touch_in_rect(ev, 256, 4, 180, 56)) {
                s_drag_mode = DRAG_BPM;
                s_drag_x0 = 200; s_drag_w = 290;
            } else if (p4_touch_in_rect(ev, 444, 4, 144, 56)) {
                p4_ctrl_set_value(NOVA_CTRL_PLAY, 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (p4_touch_in_rect(ev, 594, 4, 120, 56)) {
                p4_ctrl_set_value(NOVA_CTRL_REC, 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (p4_touch_in_rect(ev, 720, 4, 120, 56)) {
                p4_ctrl_set_value(NOVA_CTRL_ARP, 1.0f, P4_CTRL_SRC_HARDWARE);
            }
            return;
        }

        if (page == NOVA_PAGE_MIX) {
            if (p4_touch_in_rect(ev, 24, 74, 1232, 132)) {
                s_drag_mode = DRAG_XY_FILTER;
                s_drag_x0 = 24; s_drag_w = 1232; s_drag_y0 = 74; s_drag_h = 132;
                apply_drag(ev);
                return;
            }
            for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
                int col_i = t / 4;
                int row_i = t % 4;
                int x0 = 16 + col_i * 632;
                int y  = 218 + row_i * 102;
                if (ev->x >= x0 && ev->x < x0 + 616 && ev->y >= y && ev->y < y + 96) {
                    if (ev->x >= x0 + 186 && ev->x < x0 + 506) {
                        nova_engine_select_track((uint8_t)t);
                        s_drag_mode = DRAG_SLIDER;
                        s_drag_ctrl = NOVA_CTRL_TRK_VOL;
                        s_drag_x0 = x0 + 190; s_drag_w = 312;
                        apply_drag(ev);
                    } else if (ev->x >= x0 + 506) {
                        nova_engine_toggle_track_mute((uint8_t)t);
                    } else {
                        nova_engine_select_track((uint8_t)t);
                    }
                    return;
                }
            }
        } else if (page == NOVA_PAGE_SEQ) {
            int bank_base = (nova_engine_get_active_track() >= 4) ? 4 : 0;
            if (ev->y >= 72 && ev->y < 128) {
                if (ev->x < 174) {
                    nova_engine_select_track((uint8_t)(bank_base ? 0 : 4));
                } else if (ev->x >= 870) {
                    p4_ctrl_set_value(NOVA_CTRL_GEN, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else {
                    int i = (ev->x - 180) / 172;
                    if (i >= 0 && i < 4) nova_engine_select_track((uint8_t)(bank_base + i));
                }
                return;
            }
            for (int i = 0; i < 4; i++) {
                int y = 138 + i * 122;
                if (ev->y >= y + 16 && ev->y < y + 112) {
                    int step = (ev->x - 24) / 77;
                    if (step >= 0 && step < NOVA_NUM_STEPS) {
                        nova_engine_toggle_step((uint8_t)(bank_base + i), (uint8_t)step);
                    }
                    return;
                }
            }
        } else if (page == NOVA_PAGE_SYNTH) {
            int bank_base = (nova_engine_get_active_track() >= 4) ? 4 : 0;
            if (ev->y >= 72 && ev->y < 128) {
                if (ev->x < 174) {
                    nova_engine_select_track((uint8_t)(bank_base ? 0 : 4));
                } else {
                    int i = (ev->x - 180) / 272;
                    if (i >= 0 && i < 4) nova_engine_select_track((uint8_t)(bank_base + i));
                }
                return;
            }
            /* Voice Selector Bar (y = 130..182): < PREV | NAME | NEXT > */
            if (ev->y >= 130 && ev->y < 184) {
                if (ev->x < 200) {
                    p4_ctrl_set_value(NOVA_CTRL_VOICE_PREV, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else {
                    p4_ctrl_set_value(NOVA_CTRL_VOICE_NEXT, 1.0f, P4_CTRL_SRC_HARDWARE);
                }
                return;
            }
            if (p4_touch_in_rect(ev, 24, 188, 608, 142)) {
                s_drag_mode = DRAG_XY_ADSR;
                s_drag_x0 = 24; s_drag_w = 608; s_drag_y0 = 188; s_drag_h = 142;
                apply_drag(ev);
                return;
            }
            if (p4_touch_in_rect(ev, 648, 188, 608, 142)) {
                s_drag_mode = DRAG_XY_FILTER;
                s_drag_x0 = 648; s_drag_w = 608; s_drag_y0 = 188; s_drag_h = 142;
                apply_drag(ev);
                return;
            }
            static const uint16_t syn_ctrls[4] = {
                NOVA_CTRL_SHAPE, NOVA_CTRL_TIMBRE, NOVA_CTRL_CUTOFF, NOVA_CTRL_RESO
            };
            for (int i = 0; i < 4; i++) {
                int y = 336 + i * 72;
                if (ev->y >= y && ev->y < y + 70 && ev->x >= 180) {
                    s_drag_mode = DRAG_SLIDER;
                    s_drag_ctrl = syn_ctrls[i];
                    s_drag_x0 = 210; s_drag_w = 920;
                    apply_drag(ev);
                    return;
                }
            }
        } else if (page == NOVA_PAGE_FX) {
            nova_fx_rack_snapshot_t rk;
            nova_fx_rack_get_snapshot(&rk);
            uint8_t sel = (rk.selected_slot < NOVA_FX_NUM_SLOTS) ? rk.selected_slot : 0;

            /* 1. Top 6-Slot Modular Chain (y = 96..268) */
            if (ev->y >= 96 && ev->y <= 268) {
                for (int i = 0; i < NOVA_FX_NUM_SLOTS; i++) {
                    int x = 52 + i * 198;
                    if (ev->x >= x && ev->x < x + 180) {
                        nova_fx_rack_select_slot((uint8_t)i);
                        if (ev->y >= 216) {
                            nova_fx_rack_toggle_slot((uint8_t)i);
                        }
                        return;
                    }
                }
            }
            /* 2. Inspector Header ON/OFF Pill (y = 282..326) */
            if (ev->y >= 282 && ev->y <= 326 && ev->x >= 1044 && ev->x <= 1236) {
                nova_fx_rack_toggle_slot(sel);
                return;
            }
            /* 3. 2x4 Effect Type Selector Grid (y = 328..418) */
            if (ev->y >= 328 && ev->y <= 418) {
                int row = (ev->y >= 372) ? 1 : 0;
                for (int c = 0; c < 4; c++) {
                    int tx = 44 + c * 300;
                    if (ev->x >= tx && ev->x < tx + 280) {
                        nova_fx_rack_set_type(sel, (uint8_t)(row * 4 + c));
                        return;
                    }
                }
            }
            /* 4. Bottom 4 Hardware-Aligned Parameter Cards (y = 422..594) */
            if (ev->y >= 422 && ev->y <= 594) {
                for (int p = 0; p < NOVA_FX_NUM_PARAMS; p++) {
                    int px = 44 + p * 300;
                    if (ev->x >= px && ev->x < px + 280) {
                        s_drag_mode     = DRAG_FX_PARAM;
                        s_drag_fx_slot  = sel;
                        s_drag_fx_param = (uint8_t)p;
                        s_drag_x0       = (int16_t)(px + 16);
                        s_drag_w        = 248;
                        apply_drag(ev);
                        return;
                    }
                }
            }
        } else if (page == NOVA_PAGE_SD) {
            if (p4_touch_in_rect(ev, 652, 84, 604, 216)) {
                p4_ctrl_set_value(NOVA_CTRL_TAPE, 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (p4_touch_in_rect(ev, 736, 316, 254, 66)) {
                p4_ctrl_set_value(NOVA_CTRL_SD_SAVE, 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (p4_touch_in_rect(ev, 1002, 316, 258, 66)) {
                p4_ctrl_set_value(NOVA_CTRL_SD_LOAD, 1.0f, P4_CTRL_SRC_HARDWARE);
            } else if (ev->y >= 400 && ev->y < 610) {
                int slot = (ev->x - 24) / 154;
                if (slot >= 0 && slot < 8) nova_engine_select_slot((uint8_t)slot);
            }
        } else if (page == NOVA_PAGE_SET) {
            /* Left column: 4 global sliders (x = 28..784, y = 114 + i*126) */
            if (ev->x < 800) {
                static const uint16_t set_ctrls[4] = {
                    NOVA_CTRL_BRIGHT, NOVA_CTRL_VOLUME, NOVA_CTRL_GAIN, NOVA_CTRL_SWING
                };
                for (int i = 0; i < 4; i++) {
                    int y = 110 + i * 126;
                    if (ev->y >= y && ev->y < y + 114) {
                        s_drag_mode = DRAG_SLIDER;
                        s_drag_ctrl = set_ctrls[i];
                        s_drag_x0 = 28; s_drag_w = 756;
                        apply_drag(ev);
                        return;
                    }
                }
            } else {
                /* Right column: Speaker PA, Link Sync, Save Defaults, MIDI Panic, OTA Slot Launcher */
                if (p4_touch_in_rect(ev, 812, 114, 214, 68)) {
                    p4_ctrl_set_value(NOVA_CTRL_SPK_PA, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else if (p4_touch_in_rect(ev, 1042, 114, 214, 68)) {
                    p4_ctrl_set_value(NOVA_CTRL_LINK_SYNC, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else if (p4_touch_in_rect(ev, 812, 196, 140, 68)) {
                    p4_ctrl_set_value(NOVA_CTRL_SAVE_CFG, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else if (p4_touch_in_rect(ev, 964, 196, 140, 68)) {
                    p4_ctrl_set_value(NOVA_CTRL_PANIC, 1.0f, P4_CTRL_SRC_HARDWARE);
                } else if (p4_touch_in_rect(ev, 1116, 196, 140, 68)) {
                    nova_engine_toast("REBOOTING P4...");
                    p4_ota_reboot();
                } else if (p4_touch_in_rect(ev, 822, 282, 134, 34)) {
                    s_sd_tab = false;
                } else if (p4_touch_in_rect(ev, 962, 282, 154, 34)) {
                    s_sd_tab = true;
                    s_sd_fw_cnt = p4_ota_sd_list(s_sd_fws, P4_OTA_SD_MAX_BINS);
                    s_sd_page = 0;
                } else if (s_sd_tab && p4_touch_in_rect(ev, 1124, 282, 56, 34)) {
                    if (s_sd_page > 0) s_sd_page--;
                } else if (s_sd_tab && p4_touch_in_rect(ev, 1186, 282, 58, 34)) {
                    if ((s_sd_page + 1u) * 3u < s_sd_fw_cnt) s_sd_page++;
                } else if (ev->y >= 320 && ev->y < 486) {
                    size_t row = (size_t)((ev->y - 320) / 54);
                    if (s_sd_tab) {
                        size_t idx = s_sd_page * 3u + row;
                        if (idx < s_sd_fw_cnt && !s_sd_fws[idx].running) {
                            esp_err_t err = p4_ota_sd_boot(s_sd_fws[idx].filename,
                                                           sd_flash_progress_cb,
                                                           (void *)s_sd_fws[idx].app_name);
                            if (err != ESP_OK) {
                                nova_engine_toast("SD LOAD FAILED (CHECK USB PT)");
                            }
                        }
                    } else if (row < s_ota_slot_cnt && s_ota_slots[row].valid && !s_ota_slots[row].running) {
                        nova_engine_toast("SWITCHING SYNTH...");
                        p4_ota_switch_slot((uint8_t)row);
                    }
                }
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE) {
        if (s_drag_mode != DRAG_NONE && ev->pointer_id == s_drag_ptr) {
            apply_drag(ev);
        }
    } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        if (ev->pointer_id == s_drag_ptr) s_drag_mode = DRAG_NONE;
    }
}

void nova_ui_handle_touch(const p4_touch_event_t *ev)
{
    if (!ev) return;
    nova_page_t page = nova_engine_get_page();
    if (p4_display_width() >= 1000) {
        handle_touch_hd(ev, page);
        return;
    }

    /* Compact 240x240 WebUI Virtual Display touch fallback */
    if (ev->type == P4_TOUCH_DOWN) {
        s_drag_mode = DRAG_NONE;
        s_drag_ptr = ev->pointer_id;
        if (ev->y >= 214) {
            int tab = ev->x / 40;
            if (tab >= 0 && tab < NOVA_NUM_PAGES)
                p4_ctrl_set_value((uint16_t)(NOVA_CTRL_PG_MIX + tab), 1.0f, P4_CTRL_SRC_HARDWARE);
            return;
        }
        if (page == NOVA_PAGE_FX) {
            static const uint16_t fx_c[4] = { NOVA_CTRL_DLY_MIX, NOVA_CTRL_DLY_FB, NOVA_CTRL_REV_MIX, NOVA_CTRL_DRIVE };
            for (int i = 0; i < 4; i++) {
                if (ev->y >= 54 + i * 38 && ev->y < 92 + i * 38) {
                    s_drag_mode = DRAG_SLIDER; s_drag_ctrl = fx_c[i]; s_drag_x0 = 8; s_drag_w = 224;
                    apply_drag(ev); return;
                }
            }
        } else if (page == NOVA_PAGE_SYNTH) {
            static const uint16_t syn_c[4] = { NOVA_CTRL_SHAPE, NOVA_CTRL_TIMBRE, NOVA_CTRL_CUTOFF, NOVA_CTRL_RESO };
            for (int i = 0; i < 4; i++) {
                if (ev->y >= 116 + i * 18 && ev->y < 134 + i * 18) {
                    s_drag_mode = DRAG_SLIDER; s_drag_ctrl = syn_c[i]; s_drag_x0 = 56; s_drag_w = 174;
                    apply_drag(ev); return;
                }
            }
        } else if (page == NOVA_PAGE_MIX) {
            for (int t = 0; t < NOVA_NUM_TRACKS; t++) {
                if (ev->y >= 106 + t * 25 && ev->y < 131 + t * 25) {
                    nova_engine_select_track((uint8_t)t);
                    s_drag_mode = DRAG_SLIDER; s_drag_ctrl = NOVA_CTRL_TRK_VOL; s_drag_x0 = 72; s_drag_w = 122;
                    apply_drag(ev); return;
                }
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE && s_drag_mode != DRAG_NONE && ev->pointer_id == s_drag_ptr) {
        apply_drag(ev);
    } else if (ev->type == P4_TOUCH_UP || ev->type == P4_TOUCH_CANCEL) {
        if (ev->pointer_id == s_drag_ptr) s_drag_mode = DRAG_NONE;
    }
}
