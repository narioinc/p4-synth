#include "gran_ui.h"
#include "gran_engine.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_settings_ui.h"

/* Palette */
#define C_BG      p4_rgb565(7, 10, 20)
#define C_PANEL   p4_rgb565(15, 22, 40)
#define C_PANEL2  p4_rgb565(24, 34, 60)
#define C_BORDER  p4_rgb565(46, 66, 108)
#define C_CYAN    p4_rgb565(56, 189, 248)
#define C_VIOLET  p4_rgb565(167, 139, 250)
#define C_GREEN   p4_rgb565(52, 211, 153)
#define C_AMBER   p4_rgb565(251, 191, 36)
#define C_ROSE    p4_rgb565(244, 63, 94)
#define C_WHITE   p4_rgb565(241, 245, 249)
#define C_MUTED   p4_rgb565(132, 150, 182)
#define C_WAVE    p4_rgb565(30, 62, 104)
#define C_WAVE_HI p4_rgb565(52, 114, 178)

static int s_sd_page = 0;

static inline float clamp01(float v)
{
    return (v < 0.0f) ? 0.0f : ((v > 1.0f) ? 1.0f : v);
}

void gran_ui_register_controls(void)
{
    static const p4_ctrl_desc_t ctrls[] = {
        /* Cloud */
        { .id = GCTRL_POS,        .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "Cloud", .label = "Pos",      .def = 0.25f, .midi_cc = 1,  .midi_note = -1,
          .hw = { .type = P4_HW_ADC, .gpio_a = -1, .gpio_b = -1, .gpio_push = -1, .led_gpio = -1, .adc_channel = 6, .adc_min = 20, .adc_max = 3400 } },
        { .id = GCTRL_SIZE,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud", .label = "Size",     .def = 0.35f, .midi_cc = 72, .midi_note = -1 },
        { .id = GCTRL_DENSITY,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud", .label = "Density",  .def = 0.55f, .midi_cc = 73, .midi_note = -1 },
        { .id = GCTRL_SPRAY,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Cloud", .label = "Spray",    .def = 0.18f, .midi_cc = 75, .midi_note = -1 },
        /* Grain */
        { .id = GCTRL_PITCH,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "Pitch",    .def = 0.50f, .midi_cc = 70, .midi_note = -1 },
        { .id = GCTRL_PITCH_JIT,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "PitchJit", .def = 0.05f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_TILT,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "WinTilt",  .def = 0.50f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_REV_PROB,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "Reverse",  .def = 0.10f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_OCT_PROB,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "OctShim",  .def = 0.12f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_SPREAD,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "Spread",   .def = 0.85f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_SCAN,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "Scan",     .def = 0.50f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_SUB_MIX,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Grain", .label = "SubOsc",   .def = 0.15f, .midi_cc = -1, .midi_note = -1 },
        /* Filter & Env */
        { .id = GCTRL_CUTOFF,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Cutoff",   .def = 0.82f, .midi_cc = 74, .midi_note = -1 },
        { .id = GCTRL_RESO,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Reso",     .def = 0.15f, .midi_cc = 71, .midi_note = -1 },
        { .id = GCTRL_ATTACK,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Attack",   .def = 0.12f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_DECAY,      .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Decay",    .def = 0.25f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_SUSTAIN,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Sustain",  .def = 0.85f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_RELEASE,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "Release",  .def = 0.45f, .midi_cc = -1, .midi_note = -1 },
        /* LFOs */
        { .id = GCTRL_LFO1_RATE,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "LFO1 Rt",  .def = 0.18f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_LFO1_DEPTH, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "LFO1 Dp",  .def = 0.15f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_LFO2_RATE,  .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "LFO2 Rt",  .def = 0.10f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_LFO2_DEPTH, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "Mod",   .label = "LFO2 Dp",  .def = 0.00f, .midi_cc = -1, .midi_note = -1 },
        /* Space FX & Master */
        { .id = GCTRL_CHORUS_MIX, .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "Chorus",   .def = 0.30f, .midi_cc = 93, .midi_note = -1 },
        { .id = GCTRL_DLY_TIME,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "DlyTime",  .def = 0.38f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_DLY_FB,     .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "DlyFB",    .def = 0.42f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_DLY_MIX,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "Delay",    .def = 0.28f, .midi_cc = 94, .midi_note = -1 },
        { .id = GCTRL_REV_SIZE,   .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "RevSize",  .def = 0.72f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_REV_MIX,    .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "Reverb",   .def = 0.45f, .midi_cc = 91, .midi_note = -1 },
        { .id = GCTRL_GAIN,       .type = P4_CTRL_POT,    .widget = P4_WIDGET_KNOB,   .group = "FX",    .label = "Gain",     .def = 0.35f, .midi_cc = -1, .midi_note = -1 },
        { .id = GCTRL_VOLUME,     .type = P4_CTRL_FADER,  .widget = P4_WIDGET_SLIDER, .group = "FX",    .label = "Master",   .def = 0.92f, .midi_cc = 7,  .midi_note = -1,
          .hw = { .type = P4_HW_ADC, .gpio_a = -1, .gpio_b = -1, .gpio_push = -1, .led_gpio = -1, .adc_channel = 5, .adc_min = 20, .adc_max = 3400 } },
        /* Perf Toggles */
        { .id = GCTRL_HOLD,       .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "Perf",  .label = "HOLD",     .def = 0.0f,  .toggle = true, .midi_cc = 64, .midi_note = -1 },
        { .id = GCTRL_FREEZE,     .type = P4_CTRL_BUTTON, .widget = P4_WIDGET_SWITCH, .group = "Perf",  .label = "FREEZE",   .def = 0.0f,  .toggle = true, .midi_cc = 65, .midi_note = -1 },
    };
    for (size_t i = 0; i < sizeof(ctrls) / sizeof(ctrls[0]); i++) {
        p4_ctrl_register(&ctrls[i]);
    }
}

/* Helpers */
static void draw_btn(int x, int y, int w, int h, const char *txt,
                     uint16_t bg, uint16_t fg, uint16_t brd, int scale)
{
    p4_gfx_fill_rect(x, y, w, h, bg);
    p4_gfx_rect(x, y, w, h, brd);
    int cw = 6 * scale;
    int ch = 8 * scale;
    int tw = (int)strlen(txt) * cw;
    int tx = x + (w - tw) / 2;
    if (tx < x + 4) tx = x + 4;
    p4_gfx_text(tx, y + (h - ch) / 2, txt, fg, bg, (uint8_t)scale);
}

static void draw_slider(int x, int y, int w, int h, const char *lbl, const char *val_str,
                        float val, uint16_t col)
{
    val = clamp01(val);
    p4_gfx_fill_rect(x, y, w, h, C_PANEL);
    p4_gfx_rect(x, y, w, h, C_BORDER);
    p4_gfx_text(x + 12, y + 8, lbl, C_WHITE, C_PANEL, 2);
    int vw = (int)strlen(val_str) * 12;
    p4_gfx_text(x + w - vw - 12, y + 8, val_str, col, C_PANEL, 2);

    int bx = x + 12, by = y + 32, bw = w - 24, bh = h - 42;
    if (bh < 14) bh = 14;
    p4_gfx_fill_rect(bx, by, bw, bh, C_BG);
    int fw = (int)(val * (float)(bw - 4));
    if (fw > 0) p4_gfx_fill_rect(bx + 2, by + 2, fw, bh - 4, col);
    p4_gfx_rect(bx, by, bw, bh, C_BORDER);
}

typedef struct {
    uint16_t    ctrl_id;
    const char *label;
    float       val;
    char        val_str[20];
    uint16_t    col;
} enc_card_t;

static void get_page_enc_cards(const gran_snapshot_t *s, enc_card_t out[4])
{
    if (s->page == GRAN_PAGE_CLOUD) {
        out[0] = (enc_card_t){ GCTRL_POS,     "POSITION",   s->pos,     "", C_CYAN };
        out[1] = (enc_card_t){ GCTRL_SIZE,    "GRAIN SIZE", s->size,    "", C_VIOLET };
        out[2] = (enc_card_t){ GCTRL_DENSITY, "DENSITY",    s->density, "", C_GREEN };
        out[3] = (enc_card_t){ GCTRL_SPRAY,   "SPRAY",      s->spray,   "", C_AMBER };
        snprintf(out[0].val_str, 20, "%3d%%", (int)(s->pos * 100.0f));
        snprintf(out[1].val_str, 20, "%3d MS", 12 + (int)(s->size * 488.0f));
        snprintf(out[2].val_str, 20, "%2d/S", 2 + (int)(s->density * 62.0f));
        snprintf(out[3].val_str, 20, "%3d%%", (int)(s->spray * 100.0f));
    } else if (s->page == GRAN_PAGE_GRAIN) {
        out[0] = (enc_card_t){ GCTRL_PITCH,     "PITCH",     s->pitch,     "", C_AMBER };
        out[1] = (enc_card_t){ GCTRL_PITCH_JIT, "JITTER",    s->pitch_jit, "", C_VIOLET };
        out[2] = (enc_card_t){ GCTRL_TILT,      "WIN TILT",  s->tilt,      "", C_CYAN };
        out[3] = (enc_card_t){ GCTRL_REV_PROB,  "REVERSE",   s->rev_prob,  "", C_ROSE };
        snprintf(out[0].val_str, 20, "%+3d ST", (int)roundf((s->pitch - 0.5f) * 48.0f));
        snprintf(out[1].val_str, 20, "%.1f ST", s->pitch_jit * 12.0f);
        snprintf(out[2].val_str, 20, "%3d%%", (int)(s->tilt * 100.0f));
        snprintf(out[3].val_str, 20, "%3d%%", (int)(s->rev_prob * 100.0f));
    } else if (s->page == GRAN_PAGE_MOD) {
        out[0] = (enc_card_t){ GCTRL_CUTOFF,     "CUTOFF",    s->cutoff,     "", C_CYAN };
        out[1] = (enc_card_t){ GCTRL_RESO,       "RESONANCE", s->reso,       "", C_ROSE };
        out[2] = (enc_card_t){ GCTRL_LFO1_RATE,  "LFO1 RATE", s->lfo1_rate,  "", C_VIOLET };
        out[3] = (enc_card_t){ GCTRL_LFO1_DEPTH, "LFO1 DPTH", s->lfo1_depth, "", C_AMBER };
        float hz = 120.0f * powf(130.0f, s->cutoff);
        if (hz >= 1000.0f) snprintf(out[0].val_str, 20, "%.1fK", hz * 0.001f);
        else snprintf(out[0].val_str, 20, "%3d HZ", (int)hz);
        snprintf(out[1].val_str, 20, "%3d%%", (int)(s->reso * 100.0f));
        snprintf(out[2].val_str, 20, "%.2f HZ", 0.05f + s->lfo1_rate * s->lfo1_rate * 8.0f);
        snprintf(out[3].val_str, 20, "%3d%%", (int)(s->lfo1_depth * 100.0f));
    } else {
        out[0] = (enc_card_t){ GCTRL_CHORUS_MIX, "CHORUS",    s->chorus_mix, "", C_CYAN };
        out[1] = (enc_card_t){ GCTRL_DLY_MIX,    "DELAY MIX", s->dly_mix,    "", C_AMBER };
        out[2] = (enc_card_t){ GCTRL_REV_SIZE,   "REV SIZE",  s->rev_size,   "", C_VIOLET };
        out[3] = (enc_card_t){ GCTRL_REV_MIX,    "REV MIX",   s->rev_mix,    "", C_GREEN };
        snprintf(out[0].val_str, 20, "%3d%%", (int)(s->chorus_mix * 100.0f));
        snprintf(out[1].val_str, 20, "%3d%%", (int)(s->dly_mix * 100.0f));
        snprintf(out[2].val_str, 20, "%3d%%", (int)(s->rev_size * 100.0f));
        snprintf(out[3].val_str, 20, "%3d%%", (int)(s->rev_mix * 100.0f));
    }
}

static const char *win_names[P4_GRAIN_WIN_COUNT] = {
    "HANN", "TUKEY", "TRI", "EXP", "GAUSS", "REV-EXP"
};
static const char *scale_names[P4_GRAIN_SCALE_COUNT] = {
    "OFF", "CHROM", "OCT", "5THS", "mPENT", "MAJOR", "DORIAN", "LYDIAN"
};
static const char *flt_names[3] = { "LP 12dB", "BP 12dB", "HP 12dB" };
static const char *lfo_w_names[4] = { "SINE", "TRI", "SAW", "S&H" };
static const char *lfo_t_names[GRAN_MOD_TARGET_COUNT] = {
    "POS", "SIZE", "DENS", "SPRAY", "PITCH", "CUTOFF", "REV%"
};
static const char *rev_names[3] = { "HALL", "SHIMMER", "CLOUD" };

static p4_settings_theme_t make_settings_theme(void)
{
    p4_settings_theme_t sth = {
        .synth_title = "P4-GRANULAR PRO",
        .bg = C_BG, .panel = C_PANEL, .panel2 = C_PANEL2, .border = C_BORDER,
        .accent = C_VIOLET, .accent2 = C_AMBER, .text = C_WHITE,
        .text_on_accent = C_BG, .muted = C_CYAN, .danger = C_ROSE, .on_panic = NULL,
    };
    return sth;
}

static void draw_page_cloud(const gran_snapshot_t *s)
{
    const int cx = 20, cy = 74, cw = 1240, ch = 392;
    p4_gfx_fill_rect(cx, cy, cw, ch, C_PANEL);
    p4_gfx_rect(cx, cy, cw, ch, C_BORDER);

    const int wx = cx + 12, wy = cy + 42, ww = cw - 24, wh = ch - 54;
    const int mid = wy + wh / 2;
    p4_gfx_fill_rect(wx, wy, ww, wh, C_BG);
    p4_gfx_hline(wx, mid, ww, p4_rgb565(22, 34, 58));

    /* Loop region highlight */
    int lx0 = wx + (int)(s->vis.loop_start * (float)ww);
    int lx1 = wx + (int)(s->vis.loop_end * (float)ww);
    if (lx1 > lx0 + 2) {
        p4_gfx_fill_rect(lx0, wy, lx1 - lx0, wh, p4_rgb565(12, 20, 38));
    }

    /* 256-bin waveform envelope */
    for (int b = 0; b < P4_GRANULAR_VIS_BINS; b++) {
        int bx0 = wx + (b * ww) / P4_GRANULAR_VIS_BINS;
        int bx1 = wx + ((b + 1) * ww) / P4_GRANULAR_VIS_BINS;
        int bw = bx1 - bx0;
        if (bw < 2) bw = 2;
        float pk = (float)s->vis.wave_peaks[b] / 127.0f;
        int bh = (int)(pk * (float)(wh / 2 - 10));
        if (bh < 2) bh = 2;
        float bn = (float)b / (float)P4_GRANULAR_VIS_BINS;
        uint16_t wc = (bn >= s->vis.loop_start && bn <= s->vis.loop_end) ? C_WAVE_HI : C_WAVE;
        p4_gfx_fill_rect(bx0, mid - bh, bw - 1, bh * 2, wc);
    }

    /* Loop brackets */
    p4_gfx_fill_rect(lx0, wy, 3, wh, C_AMBER);
    p4_gfx_fill_rect(lx1 - 2, wy, 3, wh, C_AMBER);

    /* Playhead & Spray band */
    int px = wx + (int)(s->vis.playhead_norm * (float)ww);
    int sp_px = (int)(s->spray * 0.25f * (float)ww);
    if (sp_px > 2) {
        int sx0 = px - sp_px; if (sx0 < wx) sx0 = wx;
        int sx1 = px + sp_px; if (sx1 > wx + ww) sx1 = wx + ww;
        p4_gfx_hline(sx0, wy + 2, sx1 - sx0, C_CYAN);
        p4_gfx_hline(sx0, wy + wh - 3, sx1 - sx0, C_CYAN);
    }
    p4_gfx_fill_rect(px - 1, wy, 3, wh, C_CYAN);

    /* 32 Live Floating Grain Particles */
    for (int g = 0; g < s->vis.active_count && g < P4_GRANULAR_MAX_GRAINS; g++) {
        const p4_grain_vis_item_t *gv = &s->vis.grains[g];
        int gx = wx + (int)(gv->pos_norm * (float)ww);
        int gy = wy + 18 + (int)(gv->pan * (float)(wh - 36));
        float env_bell = sinf(gv->age_norm * 3.14159265f);
        int rad = 4 + (int)(env_bell * 9.0f);
        uint16_t gc = gv->reverse ? C_ROSE : ((gv->pitch_norm > 0.35f) ? C_AMBER : ((g & 1) ? C_VIOLET : C_CYAN));
        p4_gfx_fill_rect(gx - rad, gy - rad, rad * 2 + 1, rad * 2 + 1, gc);
        p4_gfx_rect(gx - rad, gy - rad, rad * 2 + 1, rad * 2 + 1, C_WHITE);
    }

    /* Canvas Top Info Bar */
    char info[96];
    snprintf(info, sizeof(info), "%s: %s", s->src_is_sd ? "SD WAV" : "SOURCE", s->src_name);
    p4_gfx_text(cx + 16, cy + 12, info, C_WHITE, C_PANEL, 2);

    char st[64];
    snprintf(st, sizeof(st), "GRAINS %02u/32   WIN:%s   SCALE:%s",
             (unsigned)s->vis.active_count,
             win_names[s->window % P4_GRAIN_WIN_COUNT],
             scale_names[s->scale % P4_GRAIN_SCALE_COUNT]);
    int stw = (int)strlen(st) * 12;
    p4_gfx_text(cx + cw - stw - 16, cy + 12, st, C_CYAN, C_PANEL, 2);

    /* Quick Action Performance Bar (y=480..546, 6 buttons) */
    const int by = 480, bh = 66, bw = 196, gap = 12;
    draw_btn(20 + 0 * (bw + gap), by, bw, bh, s->hold ? "HOLD: ON" : "HOLD: OFF",
             s->hold ? C_AMBER : C_PANEL2, s->hold ? C_BG : C_WHITE, s->hold ? C_WHITE : C_AMBER, 2);
    draw_btn(20 + 1 * (bw + gap), by, bw, bh, s->freeze ? "FREEZE: ON" : "FREEZE",
             s->freeze ? C_CYAN : C_PANEL2, s->freeze ? C_BG : C_WHITE, s->freeze ? C_WHITE : C_CYAN, 2);
    char slb[20];
    snprintf(slb, sizeof(slb), "SLICE %u/8", (unsigned)(s->slice_idx + 1));
    draw_btn(20 + 2 * (bw + gap), by, bw, bh, slb, C_PANEL2, C_AMBER, C_BORDER, 2);
    draw_btn(20 + 3 * (bw + gap), by, bw, bh, "FULL LOOP", C_PANEL2, C_WHITE, C_BORDER, 2);
    draw_btn(20 + 4 * (bw + gap), by, bw, bh, "SEED CLOUD", C_PANEL2, C_VIOLET, C_VIOLET, 2);
    draw_btn(20 + 5 * (bw + gap), by, bw, bh, "NEXT SRC >", C_PANEL2, C_GREEN, C_GREEN, 2);
}

static void draw_page_grain(const gran_snapshot_t *s)
{
    /* Row 1: Window Shape (6 pills) */
    p4_gfx_text(22, 78, "GRAIN WINDOW ENVELOPE", C_MUTED, C_BG, 2);
    for (int i = 0; i < P4_GRAIN_WIN_COUNT; i++) {
        int x = 20 + i * 208;
        bool act = ((int)s->window == i);
        draw_btn(x, 102, 198, 56, win_names[i],
                 act ? C_CYAN : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    /* Row 2: Pitch Quantizer Scale (8 pills) */
    p4_gfx_text(22, 174, "HARMONIC PITCH QUANTIZER", C_MUTED, C_BG, 2);
    for (int i = 0; i < P4_GRAIN_SCALE_COUNT; i++) {
        int x = 20 + i * 156;
        bool act = ((int)s->scale == i);
        draw_btn(x, 198, 148, 56, scale_names[i],
                 act ? C_VIOLET : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    /* Rows 3-4: 2x2 Sliders */
    char v1[20], v2[20], v3[20], v4[20];
    snprintf(v1, sizeof(v1), "%3d%%", (int)(s->oct_prob * 100.0f));
    snprintf(v2, sizeof(v2), "%3d%%", (int)(s->spread * 100.0f));
    float sc_v = (s->scan - 0.5f) * 4.0f;
    snprintf(v3, sizeof(v3), "%+.2fX", sc_v);
    snprintf(v4, sizeof(v4), "%3d%%", (int)(s->sub_mix * 100.0f));

    draw_slider(20,  280, 610, 122, "OCTAVE SHIMMER PROB", v1, s->oct_prob, C_AMBER);
    draw_slider(650, 280, 610, 122, "STEREO CLOUD SPREAD", v2, s->spread,   C_CYAN);
    draw_slider(20,  418, 610, 122, "AUTO-SCAN SPEED",     v3, s->scan,     C_GREEN);
    draw_slider(650, 418, 610, 122, "SUB-OSC ANCHOR",      v4, s->sub_mix,  C_VIOLET);
}

static void draw_page_mod(const gran_snapshot_t *s)
{
    /* Left column: Filter Mode + ADSR */
    p4_gfx_text(22, 76, "STEREO SVF MODE", C_MUTED, C_BG, 2);
    for (int i = 0; i < 3; i++) {
        bool act = ((int)s->flt_mode == i);
        draw_btn(20 + i * 206, 100, 196, 52, flt_names[i],
                 act ? C_CYAN : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    char va[16], vd[16], vs[16], vr[16];
    snprintf(va, sizeof(va), "%3d%%", (int)(s->attack * 100.0f));
    snprintf(vd, sizeof(vd), "%3d%%", (int)(s->decay * 100.0f));
    snprintf(vs, sizeof(vs), "%3d%%", (int)(s->sustain * 100.0f));
    snprintf(vr, sizeof(vr), "%3d%%", (int)(s->release * 100.0f));
    draw_slider(20, 168, 608, 86, "AMP ATTACK",  va, s->attack,  C_GREEN);
    draw_slider(20, 264, 608, 86, "AMP DECAY",   vd, s->decay,   C_CYAN);
    draw_slider(20, 360, 608, 86, "AMP SUSTAIN", vs, s->sustain, C_VIOLET);
    draw_slider(20, 456, 608, 86, "AMP RELEASE", vr, s->release, C_AMBER);

    /* Right column: LFO 1 & LFO 2 cards */
    for (int l = 0; l < 2; l++) {
        int y0 = 76 + l * 238;
        p4_gfx_fill_rect(650, y0, 610, 226, C_PANEL);
        p4_gfx_rect(650, y0, 610, 226, C_BORDER);
        gran_lfo_wave_t w = (l == 0) ? s->lfo1_wave : s->lfo2_wave;
        gran_mod_target_t t = (l == 0) ? s->lfo1_target : s->lfo2_target;
        float rt = (l == 0) ? s->lfo1_rate : s->lfo2_rate;
        float dp = (l == 0) ? s->lfo1_depth : s->lfo2_depth;
        uint16_t col = (l == 0) ? C_VIOLET : C_AMBER;

        p4_gfx_text(666, y0 + 14, (l == 0) ? "LFO 1 MOD" : "LFO 2 MOD", col, C_PANEL, 2);
        char wb[24], tb[24];
        snprintf(wb, sizeof(wb), "WAV:%s", lfo_w_names[w & 3]);
        snprintf(tb, sizeof(tb), "DST:%s", lfo_t_names[t % GRAN_MOD_TARGET_COUNT]);
        draw_btn(820, y0 + 8, 196, 40, wb, C_PANEL2, C_WHITE, col, 2);
        draw_btn(1030, y0 + 8, 216, 40, tb, C_PANEL2, col, C_BORDER, 2);

        char rs[20], ds[20];
        snprintf(rs, sizeof(rs), "%.2f HZ", 0.05f + rt * rt * 8.0f);
        snprintf(ds, sizeof(ds), "%3d%%", (int)(dp * 100.0f));
        draw_slider(664, y0 + 58, 582, 74, "RATE",  rs, rt, col);
        draw_slider(664, y0 + 140, 582, 74, "DEPTH", ds, dp, C_CYAN);
    }
}

static void draw_page_srcfx(const gran_snapshot_t *s)
{
    /* Left top: 8 Built-In Stereo Sources (2x4 grid) */
    p4_gfx_text(22, 76, "BUILT-IN STEREO SOURCES", C_MUTED, C_BG, 2);
    for (int i = 0; i < GRAN_NUM_BUILTIN_SRCS; i++) {
        int col = i % 2;
        int row = i / 2;
        int x = 20 + col * 308;
        int y = 100 + row * 44;
        bool act = (!s->src_is_sd && s->builtin_idx == i);
        draw_btn(x, y, 298, 38, gran_engine_get_builtin_name((uint8_t)i),
                 act ? C_CYAN : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    /* Left bottom: microSD /sdcard/samples WAVs */
    char sd_hdr[48];
    snprintf(sd_hdr, sizeof(sd_hdr), "SD SAMPLES (%u)", (unsigned)s->num_sd_wavs);
    p4_gfx_text(22, 286, sd_hdr, C_AMBER, C_BG, 2);
    draw_btn(360, 280, 128, 32, "RESCAN", C_PANEL2, C_GREEN, C_BORDER, 2);
    draw_btn(498, 280, 60,  32, "<",      C_PANEL2, C_WHITE, C_BORDER, 2);
    draw_btn(566, 280, 60,  32, ">",      C_PANEL2, C_WHITE, C_BORDER, 2);

    if (s->num_sd_wavs == 0) {
        p4_gfx_fill_rect(20, 322, 608, 222, C_PANEL);
        p4_gfx_rect(20, 322, 608, 222, C_BORDER);
        p4_gfx_text(44, 412, "NO WAV FILES IN /sdcard/samples", C_MUTED, C_PANEL, 2);
    } else {
        int base = s_sd_page * 8;
        for (int i = 0; i < 8; i++) {
            int idx = base + i;
            if (idx >= s->num_sd_wavs) break;
            int col = i % 2;
            int row = i / 2;
            int x = 20 + col * 308;
            int y = 322 + row * 56;
            bool act = (s->src_is_sd && s->sd_idx == idx);
            char short_n[24];
            snprintf(short_n, sizeof(short_n), "%.20s", gran_engine_get_sd_name((uint8_t)idx));
            draw_btn(x, y, 298, 48, short_n,
                     act ? C_AMBER : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
        }
    }

    /* Right: Reverb Mode + Space/Master Sliders */
    p4_gfx_text(650, 76, "REVERB ALGORITHM", C_MUTED, C_BG, 2);
    for (int i = 0; i < 3; i++) {
        bool act = ((int)s->rev_mode == i);
        draw_btn(650 + i * 206, 100, 198, 52, rev_names[i],
                 act ? C_VIOLET : C_PANEL, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    char vt[16], vf[16], vg[16], vv[16];
    snprintf(vt, sizeof(vt), "%3d MS", 40 + (int)(s->dly_time * 760.0f));
    snprintf(vf, sizeof(vf), "%3d%%", (int)(s->dly_fb * 100.0f));
    snprintf(vg, sizeof(vg), "%.1fX", 1.0f + s->gain * 3.0f);
    snprintf(vv, sizeof(vv), "%3d%%", (int)(s->volume * 100.0f));
    draw_slider(650, 168, 610, 86, "DELAY TIME",     vt, s->dly_time, C_AMBER);
    draw_slider(650, 264, 610, 86, "DELAY FEEDBACK", vf, s->dly_fb,   C_CYAN);
    draw_slider(650, 360, 610, 86, "OUTPUT GAIN",    vg, s->gain,     C_VIOLET);
    draw_slider(650, 456, 610, 86, "MASTER VOLUME",  vv, s->volume,   C_GREEN);
}

static void draw_hd_ui(const gran_snapshot_t *s)
{
    p4_settings_theme_t sth = make_settings_theme();
    if (p4_settings_is_open()) {
        p4_settings_draw(&sth);
        return;
    }

    p4_gfx_clear(C_BG);

    /* Top Header Bar */
    p4_gfx_fill_rect(0, 0, 1280, 62, C_PANEL);
    p4_gfx_fill_rect(0, 61, 1280, 2, C_VIOLET);
    p4_gfx_text(20, 18, "P4-GRANULAR", C_VIOLET, C_PANEL, 3);

    /* 4 Page Tabs */
    static const char *tabs[GRAN_NUM_PAGES] = { "CLOUD", "GRAIN", "MOD", "SRC & FX" };
    for (int i = 0; i < GRAN_NUM_PAGES; i++) {
        bool act = ((int)s->page == i);
        draw_btn(340 + i * 136, 10, 126, 42, tabs[i],
                 act ? C_VIOLET : C_PANEL2, act ? C_BG : C_WHITE, act ? C_WHITE : C_BORDER, 2);
    }

    /* Toast or Voice status */
    if (s->toast_ticks > 0 && s->toast[0]) {
        p4_gfx_fill_rect(892, 10, 218, 42, C_AMBER);
        p4_gfx_text(902, 23, s->toast, C_BG, C_AMBER, 2);
    } else {
        char st[24];
        snprintf(st, sizeof(st), "GRAINS %02u/32", (unsigned)s->vis.active_count);
        p4_gfx_text(918, 23, st, C_CYAN, C_PANEL, 2);
    }

    p4_settings_draw_button(1124, 10, 136, 42, &sth);

    /* Active Page Content */
    switch (s->page) {
    case GRAN_PAGE_CLOUD: draw_page_cloud(s); break;
    case GRAN_PAGE_GRAIN: draw_page_grain(s); break;
    case GRAN_PAGE_MOD:   draw_page_mod(s);   break;
    case GRAN_PAGE_SRCFX: draw_page_srcfx(s); break;
    default: break;
    }

    /* Bottom Hardware-Aligned ENC 1..4 Macro Strip (y=560..704) */
    enc_card_t cards[4];
    get_page_enc_cards(s, cards);
    for (int i = 0; i < 4; i++) {
        int x = 20 + i * 312;
        int y = 560, w = 300, h = 144;
        p4_gfx_fill_rect(x, y, w, h, C_PANEL);
        p4_gfx_rect(x, y, w, h, cards[i].col);

        char eb[12];
        snprintf(eb, sizeof(eb), "ENC %d", i + 1);
        p4_gfx_fill_rect(x + 10, y + 10, 74, 26, cards[i].col);
        p4_gfx_text(x + 17, y + 15, eb, C_BG, cards[i].col, 2);

        p4_gfx_text(x + 96, y + 15, cards[i].label, C_WHITE, C_PANEL, 2);
        p4_gfx_text(x + 14, y + 54, cards[i].val_str, cards[i].col, C_PANEL, 3);

        int bx = x + 14, by = y + 98, bw = w - 28, bh = 30;
        p4_gfx_fill_rect(bx, by, bw, bh, C_BG);
        int fw = (int)(clamp01(cards[i].val) * (float)(bw - 4));
        if (fw > 0) p4_gfx_fill_rect(bx + 2, by + 2, fw, bh - 4, cards[i].col);
        p4_gfx_rect(bx, by, bw, bh, C_BORDER);
    }
}

static void draw_240_ui(const gran_snapshot_t *s)
{
    p4_gfx_fill_rect(0, 0, 240, 26, C_PANEL);
    p4_gfx_text(8, 9, "P4-GRANULAR PRO", C_VIOLET, C_PANEL, 1);
    p4_gfx_text(170, 9, s->hold ? "HOLD:ON " : "HOLD:OFF", s->hold ? C_AMBER : C_WHITE, C_PANEL, 1);

    p4_gfx_fill_rect(0, 28, 240, 182, C_BG);
    p4_gfx_rect(4, 32, 232, 174, C_BORDER);
    for (int b = 0; b < 224; b++) {
        float pk = (float)s->vis.wave_peaks[(b * P4_GRANULAR_VIS_BINS) / 224] / 127.0f;
        int h = (int)(pk * 64.0f);
        if (h > 64) h = 64;
        p4_gfx_vline(8 + b, 118 - h, h * 2 + 1, C_WAVE_HI);
    }
    int px = 8 + (int)(s->vis.playhead_norm * 222.0f);
    p4_gfx_vline(px, 36, 166, C_CYAN);
    for (int g = 0; g < s->vis.active_count && g < P4_GRANULAR_MAX_GRAINS; g++) {
        int gx = 8 + (int)(s->vis.grains[g].pos_norm * 222.0f);
        int gy = 48 + (int)(s->vis.grains[g].pan * 136.0f);
        p4_gfx_fill_rect(gx - 2, gy - 2, 5, 5, s->vis.grains[g].reverse ? C_ROSE : C_VIOLET);
    }

    p4_gfx_fill_rect(0, 212, 240, 28, C_PANEL);
    char foot[64];
    snprintf(foot, sizeof(foot), "G:%02u/32 POS:%2d%% %.12s",
             (unsigned)s->vis.active_count, (int)(s->pos * 100.0f), s->src_name);
    p4_gfx_text(8, 222, foot, C_WHITE, C_PANEL, 1);
}

void gran_ui_draw(void)
{
    static gran_snapshot_t snap;
    gran_engine_get_snapshot(&snap);
    if (p4_display_width() >= 1000) draw_hd_ui(&snap);
    else draw_240_ui(&snap);
}

void gran_ui_handle_touch(const p4_touch_event_t *ev)
{
    if (!ev) return;

    if (p4_display_width() < 1000) {
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            if (ev->y >= 30 && ev->y <= 210) {
                p4_ctrl_set_value(GCTRL_POS, clamp01((float)ev->x / 239.0f), P4_CTRL_SRC_HARDWARE);
                p4_ctrl_set_value(GCTRL_SPRAY, clamp01(1.0f - (float)(ev->y - 30) / 180.0f), P4_CTRL_SRC_HARDWARE);
            }
        } else if (ev->type == P4_TOUCH_TAP && ev->y < 30) {
            static gran_snapshot_t s;
            gran_engine_get_snapshot(&s);
            p4_ctrl_set_value(GCTRL_HOLD, s.hold ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
        }
        return;
    }

    if (p4_settings_handle_touch(ev, NULL)) return;

    static gran_snapshot_t s;
    gran_engine_get_snapshot(&s);

    /* Top Header: Page Tabs + Settings */
    if (ev->type == P4_TOUCH_DOWN) {
        for (int i = 0; i < GRAN_NUM_PAGES; i++) {
            if (p4_touch_in_rect(ev, 340 + i * 136, 10, 126, 42)) {
                gran_engine_set_page((gran_page_t)i);
                return;
            }
        }
        if (p4_touch_in_rect(ev, 1124, 10, 136, 42)) {
            p4_settings_open();
            return;
        }
    }

    /* Bottom ENC 1..4 Macro Cards (directly draggable by touch!) */
    if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) && ev->y >= 560 && ev->y <= 704) {
        enc_card_t cards[4];
        get_page_enc_cards(&s, cards);
        for (int i = 0; i < 4; i++) {
            int x = 20 + i * 312;
            if (ev->x >= x && ev->x <= x + 300) {
                float nv = clamp01((float)(ev->x - (x + 14)) / 272.0f);
                p4_ctrl_set_value(cards[i].ctrl_id, nv, P4_CTRL_SRC_HARDWARE);
                return;
            }
        }
    }

    /* Page-specific touch zones */
    if (s.page == GRAN_PAGE_CLOUD) {
        if ((ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) &&
            p4_touch_in_rect(ev, 32, 116, 1216, 338)) {
            float nx = clamp01((float)(ev->x - 32) / 1216.0f);
            float ny = clamp01(1.0f - (float)(ev->y - 116) / 338.0f);
            p4_ctrl_set_value(GCTRL_POS, nx, P4_CTRL_SRC_HARDWARE);
            p4_ctrl_set_value(GCTRL_SPRAY, ny, P4_CTRL_SRC_HARDWARE);
            return;
        }
        if (ev->type == P4_TOUCH_DOWN && ev->y >= 480 && ev->y <= 546) {
            const int bw = 196, gap = 12;
            for (int i = 0; i < 6; i++) {
                if (p4_touch_in_rect(ev, 20 + i * (bw + gap), 480, bw, 66)) {
                    if (i == 0) p4_ctrl_set_value(GCTRL_HOLD, s.hold ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
                    else if (i == 1) p4_ctrl_set_value(GCTRL_FREEZE, s.freeze ? 0.0f : 1.0f, P4_CTRL_SRC_HARDWARE);
                    else if (i == 2) gran_engine_step_slice();
                    else if (i == 3) gran_engine_set_loop(0.0f, 1.0f);
                    else if (i == 4) gran_engine_randomize();
                    else if (i == 5) {
                        if (s.src_is_sd && s.num_sd_wavs > 0) {
                            uint8_t next = (uint8_t)((s.sd_idx + 1) % s.num_sd_wavs);
                            gran_engine_select_sd_wav(next);
                        } else {
                            uint8_t next = (uint8_t)((s.builtin_idx + 1) % GRAN_NUM_BUILTIN_SRCS);
                            gran_engine_select_builtin(next);
                        }
                    }
                    return;
                }
            }
        }
    } else if (s.page == GRAN_PAGE_GRAIN) {
        if (ev->type == P4_TOUCH_DOWN) {
            for (int i = 0; i < P4_GRAIN_WIN_COUNT; i++) {
                if (p4_touch_in_rect(ev, 20 + i * 208, 102, 198, 56)) {
                    gran_engine_set_window((p4_grain_window_t)i);
                    return;
                }
            }
            for (int i = 0; i < P4_GRAIN_SCALE_COUNT; i++) {
                if (p4_touch_in_rect(ev, 20 + i * 156, 198, 148, 56)) {
                    gran_engine_set_scale((p4_grain_scale_t)i);
                    return;
                }
            }
        }
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            if (p4_touch_in_rect(ev, 20,  280, 610, 122)) p4_ctrl_set_value(GCTRL_OCT_PROB, clamp01((float)(ev->x - 32) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 650, 280, 610, 122)) p4_ctrl_set_value(GCTRL_SPREAD,   clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 20,  418, 610, 122)) p4_ctrl_set_value(GCTRL_SCAN,     clamp01((float)(ev->x - 32) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 650, 418, 610, 122)) p4_ctrl_set_value(GCTRL_SUB_MIX,  clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
        }
    } else if (s.page == GRAN_PAGE_MOD) {
        if (ev->type == P4_TOUCH_DOWN) {
            for (int i = 0; i < 3; i++) {
                if (p4_touch_in_rect(ev, 20 + i * 206, 100, 196, 52)) {
                    gran_engine_set_flt_mode((gran_flt_mode_t)i);
                    return;
                }
            }
            for (int l = 0; l < 2; l++) {
                int y0 = 76 + l * 238;
                gran_lfo_wave_t w = (l == 0) ? s.lfo1_wave : s.lfo2_wave;
                gran_mod_target_t t = (l == 0) ? s.lfo1_target : s.lfo2_target;
                if (p4_touch_in_rect(ev, 820, y0 + 8, 196, 40)) {
                    gran_engine_set_lfo(l, (gran_lfo_wave_t)((w + 1) & 3), t);
                    return;
                }
                if (p4_touch_in_rect(ev, 1030, y0 + 8, 216, 40)) {
                    gran_engine_set_lfo(l, w, (gran_mod_target_t)((t + 1) % GRAN_MOD_TARGET_COUNT));
                    return;
                }
            }
        }
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            if (p4_touch_in_rect(ev, 20, 168, 608, 86)) p4_ctrl_set_value(GCTRL_ATTACK,  clamp01((float)(ev->x - 32) / 584.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 20, 264, 608, 86)) p4_ctrl_set_value(GCTRL_DECAY,   clamp01((float)(ev->x - 32) / 584.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 20, 360, 608, 86)) p4_ctrl_set_value(GCTRL_SUSTAIN, clamp01((float)(ev->x - 32) / 584.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 20, 456, 608, 86)) p4_ctrl_set_value(GCTRL_RELEASE, clamp01((float)(ev->x - 32) / 584.0f), P4_CTRL_SRC_HARDWARE);

            if (p4_touch_in_rect(ev, 664, 134, 582, 74)) p4_ctrl_set_value(GCTRL_LFO1_RATE,  clamp01((float)(ev->x - 676) / 558.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 664, 216, 582, 74)) p4_ctrl_set_value(GCTRL_LFO1_DEPTH, clamp01((float)(ev->x - 676) / 558.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 664, 372, 582, 74)) p4_ctrl_set_value(GCTRL_LFO2_RATE,  clamp01((float)(ev->x - 676) / 558.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 664, 454, 582, 74)) p4_ctrl_set_value(GCTRL_LFO2_DEPTH, clamp01((float)(ev->x - 676) / 558.0f), P4_CTRL_SRC_HARDWARE);
        }
    } else if (s.page == GRAN_PAGE_SRCFX) {
        if (ev->type == P4_TOUCH_DOWN) {
            for (int i = 0; i < GRAN_NUM_BUILTIN_SRCS; i++) {
                int x = 20 + (i % 2) * 308;
                int y = 100 + (i / 2) * 44;
                if (p4_touch_in_rect(ev, x, y, 298, 38)) {
                    gran_engine_select_builtin((uint8_t)i);
                    return;
                }
            }
            if (p4_touch_in_rect(ev, 360, 280, 128, 32)) {
                gran_engine_scan_sd();
                s_sd_page = 0;
                return;
            }
            if (p4_touch_in_rect(ev, 498, 280, 60, 32) && s_sd_page > 0) { s_sd_page--; return; }
            if (p4_touch_in_rect(ev, 566, 280, 60, 32) && (s_sd_page + 1) * 8 < s.num_sd_wavs) { s_sd_page++; return; }

            int base = s_sd_page * 8;
            for (int i = 0; i < 8; i++) {
                int idx = base + i;
                if (idx >= s.num_sd_wavs) break;
                int x = 20 + (i % 2) * 308;
                int y = 322 + (i / 2) * 56;
                if (p4_touch_in_rect(ev, x, y, 298, 48)) {
                    gran_engine_select_sd_wav((uint8_t)idx);
                    return;
                }
            }
            for (int i = 0; i < 3; i++) {
                if (p4_touch_in_rect(ev, 650 + i * 206, 100, 198, 52)) {
                    gran_engine_set_rev_mode((gran_rev_mode_t)i);
                    return;
                }
            }
        }
        if (ev->type == P4_TOUCH_DOWN || ev->type == P4_TOUCH_MOVE) {
            if (p4_touch_in_rect(ev, 650, 168, 610, 86)) p4_ctrl_set_value(GCTRL_DLY_TIME, clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 650, 264, 610, 86)) p4_ctrl_set_value(GCTRL_DLY_FB,   clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 650, 360, 610, 86)) p4_ctrl_set_value(GCTRL_GAIN,     clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
            if (p4_touch_in_rect(ev, 650, 456, 610, 86)) p4_ctrl_set_value(GCTRL_VOLUME,   clamp01((float)(ev->x - 662) / 586.0f), P4_CTRL_SRC_HARDWARE);
        }
    }
}
