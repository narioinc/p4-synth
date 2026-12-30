#include "guitar_ui.h"
#include "strata_drums.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_settings_ui.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

/* ── Palette (Dark Boutique Pedalboard Theme) ────────────────────────────── */
#define COL_BG      p4_rgb565(10, 14, 22)
#define COL_PANEL   p4_rgb565(20, 27, 40)
#define COL_PANEL2  p4_rgb565(30, 40, 58)
#define COL_BORDER  p4_rgb565(56, 72, 98)
#define COL_CYAN    p4_rgb565(56, 189, 248)
#define COL_AMBER   p4_rgb565(251, 191, 36)
#define COL_PURPLE  p4_rgb565(168, 85, 247)
#define COL_EMERALD p4_rgb565(52, 211, 153)
#define COL_PINK    p4_rgb565(244, 114, 182)
#define COL_TEAL    p4_rgb565(45, 212, 191)
#define COL_ORANGE  p4_rgb565(249, 115, 22)
#define COL_ROSE    p4_rgb565(244, 63, 94)
#define COL_TEXT    p4_rgb565(240, 246, 255)
#define COL_MUTED   p4_rgb565(138, 158, 188)

typedef enum {
    PAGE_SYNTH = 0,
    PAGE_BANKS = 1,
    PAGE_SPACE = 2,
    PAGE_DRUMS = 3,
} ui_page_t;

static ui_page_t s_page = PAGE_SYNTH;
static uint8_t   s_bank_view = 0;
static uint8_t   s_drum_half = 0; /* 0 = voices 0..7, 1 = voices 8..15 */
static uint8_t   s_rig_slot  = 0; /* 0..7 user SD preset slot */
static char      s_rig_msg[32] = "";
static int       s_rig_msg_ttl = 0;

/* Active rotary touch-knob drag state */
static int   s_drag_knob = -1; /* 0..7 on current page */
static int   s_drag_y0   = 0;
static float s_drag_v0   = 0.0f;

static p4_settings_theme_t s_set_theme;
static float s_knob_cos[49];
static float s_knob_sin[49];

static uint16_t bank_color(uint8_t bank)
{
    switch (bank) {
    case 0:  return COL_CYAN;
    case 1:  return COL_AMBER;
    case 2:  return COL_PURPLE;
    case 3:  return COL_EMERALD;
    case 4:  return COL_PINK;
    case 5:  return COL_TEAL;
    default: return COL_ORANGE;
    }
}

static const char *bank_name(uint8_t bank)
{
    static const char *k_bn[7] = { "ANALOG", "FILTER", "PITCH", "MOD/FX", "CHIPTUNE", "AMBIENT", "INDUST" };
    return (bank < 7) ? k_bn[bank] : "INDUST";
}

void guitar_ui_init(void)
{
    s_set_theme = (p4_settings_theme_t){
        .bg             = COL_BG,
        .panel          = COL_PANEL,
        .panel2         = COL_PANEL2,
        .border         = COL_BORDER,
        .accent         = COL_CYAN,
        .accent2        = COL_AMBER,
        .text           = COL_TEXT,
        .muted          = COL_MUTED,
        .text_on_accent = COL_BG,
        .danger         = COL_ROSE,
        .synth_title    = "P4-STRATA",
        .on_panic       = NULL,
    };
    const float a_start = 135.0f * (M_PI / 180.0f);
    const float a_span  = 270.0f * (M_PI / 180.0f);
    for (int s = 0; s <= 48; s++) {
        float ang = a_start + a_span * ((float)s / 48.0f);
        s_knob_cos[s] = cosf(ang);
        s_knob_sin[s] = sinf(ang);
    }
    p4_settings_init();
}

static void draw_centered_text(int x, int y, int w, int h, const char *txt, uint16_t col, int scale)
{
    if (!txt) return;
    int tw = (int)strlen(txt) * 6 * scale;
    int tx = x + (w - tw) / 2;
    if (tx < x + 4) tx = x + 4;
    int ty = y + (h - 7 * scale) / 2;
    p4_gfx_text_trans(tx, ty, txt, col, scale);
}

static void draw_pill(int x, int y, int w, int h, const char *lbl, int scale,
                      uint16_t bg, uint16_t fg, uint16_t brd)
{
    p4_gfx_fill_round_rect(x, y, w, h, 6, bg);
    p4_gfx_round_rect(x, y, w, h, 6, brd);
    draw_centered_text(x, y, w, h, lbl, fg, scale);
}

/* Crisp 270-degree vector rotary knob with thick glowing arc + dial cap + readout */
static void draw_knob(int x, int y, int w, int h, const char *label,
                      const char *val_txt, float val, uint16_t accent, bool active)
{
    p4_gfx_fill_round_rect(x, y, w, h, 8, COL_PANEL);
    p4_gfx_round_rect(x, y, w, h, 8, active ? accent : COL_BORDER);
    if (active) {
        p4_gfx_round_rect(x + 1, y + 1, w - 2, h - 2, 7, accent);
    }

    draw_centered_text(x, y + 8, w, 20, label, active ? accent : COL_TEXT, 2);

    int cx = x + w / 2;
    int cy = y + h / 2 + 4;
    int r_arc = (h < 190) ? 44 : 52;
    int r_cap = r_arc - 12;

    /* 270-deg arc from 135 deg (bottom-left) clockwise to 405 deg (bottom-right) */
    const int steps = 48;
    const float a_start = 135.0f * (M_PI / 180.0f);
    const float a_span  = 270.0f * (M_PI / 180.0f);
    int lit_steps = (int)(val * (float)steps + 0.5f);

    for (int s = 0; s <= steps; s++) {
        float ca = s_knob_cos[s], sa = s_knob_sin[s];
        uint16_t col = (s <= lit_steps) ? accent : COL_PANEL2;
        for (int dr = -2; dr <= 2; dr++) {
            int px = cx + (int)((float)(r_arc + dr) * ca);
            int py = cy + (int)((float)(r_arc + dr) * sa);
            p4_gfx_fill_rect(px, py, 2, 2, col);
        }
    }

    /* Dial body & crisp indicator needle */
    p4_gfx_fill_circle(cx, cy, r_cap, COL_PANEL2);
    p4_gfx_circle(cx, cy, r_cap, active ? accent : COL_BORDER);
    float ptr_ang = a_start + a_span * val;
    int nx0 = cx + (int)((float)(r_cap - 18) * cosf(ptr_ang));
    int ny0 = cy + (int)((float)(r_cap - 18) * sinf(ptr_ang));
    int nx1 = cx + (int)((float)(r_cap - 3)  * cosf(ptr_ang));
    int ny1 = cy + (int)((float)(r_cap - 3)  * sinf(ptr_ang));
    p4_gfx_line(nx0, ny0, nx1, ny1, COL_TEXT);
    p4_gfx_line(nx0 + 1, ny0, nx1 + 1, ny1, accent);

    draw_centered_text(x, y + h - 28, w, 20, val_txt, accent, 2);
}

static float *get_knob_ptr(ui_page_t page, int idx)
{
    gsynth_params_t *p = gsynth_params();
    if (page == PAGE_SYNTH) {
        switch (idx) {
        case 0: return &p->p[0];
        case 1: return &p->p[1];
        case 2: return &p->p[2];
        case 3: return &p->p[3];
        case 4: return &p->mix;
        case 5: return &p->gate;
        case 6: return &p->dly_mix;
        case 7: return &p->rev_mix;
        default: return NULL;
        }
    } else if (page == PAGE_SPACE) {
        switch (idx) {
        case 0: return &p->in_gain;
        case 1: return &p->gate;
        case 2: return &p->dly_time;
        case 3: return &p->dly_fb;
        case 4: return &p->dly_mix;
        case 5: return &p->rev_size;
        case 6: return &p->rev_damp;
        case 7: return &p->rev_mix;
        default: return NULL;
        }
    }
    return NULL;
}

static int hit_test_knob(ui_page_t page, int tx, int ty)
{
    if (page == PAGE_SYNTH) {
        int y_rows[2] = { 216, 468 };
        int h_row = 240;
        for (int r = 0; r < 2; r++) {
            if (ty >= y_rows[r] && ty <= y_rows[r] + h_row) {
                for (int c = 0; c < 4; c++) {
                    int x0 = 20 + c * 314;
                    if (tx >= x0 && tx <= x0 + 298) return r * 4 + c;
                }
            }
        }
    } else if (page == PAGE_SPACE) {
        int y_rows[2] = { 142, 430 };
        int h_row = 272;
        for (int r = 0; r < 2; r++) {
            if (ty >= y_rows[r] && ty <= y_rows[r] + h_row) {
                for (int c = 0; c < 4; c++) {
                    int x0 = 20 + c * 314;
                    if (tx >= x0 && tx <= x0 + 298) return r * 4 + c;
                }
            }
        }
    }
    return -1;
}

void guitar_ui_handle_touch(const p4_touch_event_t *ev)
{
    if (!ev) return;

    if (p4_settings_is_open()) {
        p4_settings_handle_touch(ev, &s_set_theme);
        return;
    }

    int tx = ev->x, ty = ev->y;

    if (ev->type == P4_TOUCH_UP) {
        s_drag_knob = -1;
        return;
    }

    if (ev->type == P4_TOUCH_MOVE && s_drag_knob >= 0) {
        float *ptr = get_knob_ptr(s_page, s_drag_knob);
        if (ptr) {
            float dv = (float)(s_drag_y0 - ty) / 160.0f;
            float nv = s_drag_v0 + dv;
            if (nv < 0.0f) nv = 0.0f;
            if (nv > 1.0f) nv = 1.0f;
            *ptr = nv;
        }
        return;
    }

    if (ev->type != P4_TOUCH_DOWN) return;

    /* ── Top Header Bar (y <= 64) ── */
    if (ty <= 64) {
        if (tx >= 166 && tx < 282) { s_page = PAGE_SYNTH; return; }
        if (tx >= 286 && tx < 402) { s_page = PAGE_BANKS; s_bank_view = gsynth_get_engine() / 8; return; }
        if (tx >= 406 && tx < 522) { s_page = PAGE_SPACE; return; }
        if (tx >= 526 && tx < 650) { s_page = PAGE_DRUMS; return; }
        if (tx >= 920 && tx < 1038) {
            gsynth_params()->freeze = !gsynth_params()->freeze;
            return;
        }
        if (tx >= 1048 && tx < 1166) {
            gsynth_params()->bypass = !gsynth_params()->bypass;
            return;
        }
        if (tx >= 1176) {
            p4_settings_open();
            return;
        }
        return;
    }

    /* ── Page 0: SYNTH Performance View ── */
    if (s_page == PAGE_SYNTH) {
        /* Prev / Next engine strip (y = 74..148) */
        if (ty >= 74 && ty <= 148) {
            uint8_t cur = gsynth_get_engine();
            if (tx < 160) {
                gsynth_select_engine((uint8_t)((cur + GSYNTH_NUM_ENGINES - 1u) % GSYNTH_NUM_ENGINES));
            } else if (tx > 1120) {
                gsynth_select_engine((uint8_t)((cur + 1u) % GSYNTH_NUM_ENGINES));
            } else {
                s_page = PAGE_BANKS;
                s_bank_view = cur / 8;
            }
            return;
        }
        int k = hit_test_knob(PAGE_SYNTH, tx, ty);
        if (k >= 0) {
            float *ptr = get_knob_ptr(PAGE_SYNTH, k);
            if (ptr) {
                s_drag_knob = k;
                s_drag_y0 = ty;
                s_drag_v0 = *ptr;
            }
        }
        return;
    }

    /* ── Page 1: 56 FX BANK Selector (7 Banks x 8 Engines) ── */
    if (s_page == PAGE_BANKS) {
        if (ty >= 76 && ty <= 136) {
            int b = (tx - 20) / 178;
            if (b >= 0 && b < GSYNTH_NUM_BANKS) s_bank_view = (uint8_t)b;
            return;
        }
        if (ty >= 152 && ty <= 704) {
            int r = (ty - 152) / 276;
            int c = (tx - 20) / 314;
            if (r >= 0 && r < 2 && c >= 0 && c < 4) {
                uint8_t idx = (uint8_t)(s_bank_view * 8 + r * 4 + c);
                gsynth_select_engine(idx);
                s_page = PAGE_SYNTH;
            }
        }
        return;
    }

    /* ── Page 2: DELAY & REV Studio Rack + 8 User SD Rig Slots ── */
    if (s_page == PAGE_SPACE) {
        if (ty >= 74 && ty <= 130) {
            /* R1..R8 slot selector buttons (x = 138 .. 770) */
            if (tx >= 138 && tx < 778) {
                int sl = (tx - 138) / 80;
                if (sl >= 0 && sl < 8) s_rig_slot = (uint8_t)sl;
                return;
            }
            if (tx >= 788 && tx <= 938) {
                bool ok = gsynth_preset_load(s_rig_slot);
                snprintf(s_rig_msg, sizeof(s_rig_msg), ok ? "LOADED RIG %u" : "RIG %u EMPTY", (unsigned)(s_rig_slot + 1));
                s_rig_msg_ttl = 45;
                return;
            }
            if (tx >= 948 && tx <= 1098) {
                bool ok = gsynth_preset_save(s_rig_slot);
                snprintf(s_rig_msg, sizeof(s_rig_msg), ok ? "SAVED RIG %u" : "NO SD CARD", (unsigned)(s_rig_slot + 1));
                s_rig_msg_ttl = 45;
                return;
            }
        }
        int k = hit_test_knob(PAGE_SPACE, tx, ty);
        if (k >= 0) {
            float *ptr = get_knob_ptr(PAGE_SPACE, k);
            if (ptr) {
                s_drag_knob = k;
                s_drag_y0 = ty;
                s_drag_v0 = *ptr;
            }
        }
        return;
    }

    /* ── Page 3: 16x16 DRUMS Sequencer ── */
    if (s_page == PAGE_DRUMS) {
        strata_drums_state_t *ds = strata_drums_state();
        /* Top Drum Control Strip (y = 74..136) */
        if (ty >= 74 && ty <= 136) {
            if (tx >= 20 && tx <= 150) {
                ds->playing = !ds->playing;
                if (ds->playing) ds->cur_step = 0;
            } else if (tx >= 162 && tx <= 214) {
                ds->bpm -= 4.0f; if (ds->bpm < 60.0f) ds->bpm = 60.0f;
            } else if (tx >= 338 && tx <= 392) {
                ds->bpm += 4.0f; if (ds->bpm > 180.0f) ds->bpm = 180.0f;
            } else if (tx >= 402 && tx <= 454) {
                ds->volume -= 0.10f; if (ds->volume < 0.0f) ds->volume = 0.0f;
            } else if (tx >= 578 && tx <= 632) {
                ds->volume += 0.10f; if (ds->volume > 1.0f) ds->volume = 1.0f;
            } else if (tx >= 642 && tx <= 842) {
                ds->sync_kit = false;
                strata_drums_select_kit((uint8_t)((ds->kit + 1u) % STRATA_DRUM_KITS), false);
            } else if (tx >= 852 && tx <= 972) {
                strata_drums_load_preset(ds->kit);
            } else if (tx >= 982 && tx <= 1082) {
                strata_drums_clear();
            } else if (tx >= 1092 && tx <= 1260) {
                s_drum_half ^= 1u;
            }
            return;
        }
        /* 8 x 16 Step Matrix + Voice Audition Pads (y = 148..708) */
        if (ty >= 148 && ty <= 708) {
            int row = (ty - 148) / 70;
            if (row >= 0 && row < 8) {
                uint8_t v = (uint8_t)(s_drum_half * 8 + row);
                if (tx >= 20 && tx <= 148) {
                    strata_drums_trigger(v, 0.95f);
                } else if (tx >= 158 && tx <= 1262) {
                    int step = (tx - 158) / 69;
                    if (step >= 0 && step < STRATA_DRUM_STEPS) {
                        ds->steps[v][step] ^= 1u;
                        if (ds->steps[v][step]) strata_drums_trigger(v, 0.85f);
                    }
                }
            }
        }
    }
}

void guitar_ui_draw(const p4_usb_audio_host_status_t *ust,
                    const p4_audio_stats_t *ast,
                    const gsynth_telemetry_t *tel)
{
    if (p4_settings_is_open()) {
        p4_settings_draw(&s_set_theme);
        p4_display_flush(false);
        return;
    }

    const uint8_t eng = gsynth_get_engine();
    const gsynth_engine_meta_t *m = gsynth_get_meta(eng);
    const gsynth_params_t *p = gsynth_params();
    const uint16_t bcol = bank_color((uint8_t)m->bank);

    p4_gfx_clear(COL_BG);

    /* ── Top Header Bar (y = 0..64) ── */
    p4_gfx_fill_rect(0, 0, 1280, 64, COL_PANEL);
    p4_gfx_hline(0, 64, 1280, bcol);
    p4_gfx_hline(0, 65, 1280, bcol);

    draw_pill(12, 10, 146, 44, "P4-STRATA", 2, bcol, COL_BG, COL_TEXT);
    draw_pill(166, 10, 114, 44, "SYNTH", 2,
              s_page == PAGE_SYNTH ? COL_PANEL2 : COL_BG,
              s_page == PAGE_SYNTH ? COL_TEXT : COL_MUTED,
              s_page == PAGE_SYNTH ? bcol : COL_BORDER);
    draw_pill(286, 10, 114, 44, "56 FX", 2,
              s_page == PAGE_BANKS ? COL_PANEL2 : COL_BG,
              s_page == PAGE_BANKS ? COL_TEXT : COL_MUTED,
              s_page == PAGE_BANKS ? bcol : COL_BORDER);
    draw_pill(406, 10, 114, 44, "SPACE", 2,
              s_page == PAGE_SPACE ? COL_PANEL2 : COL_BG,
              s_page == PAGE_SPACE ? COL_TEXT : COL_MUTED,
              s_page == PAGE_SPACE ? COL_AMBER : COL_BORDER);
    const strata_drums_state_t *ds_hdr = strata_drums_state();
    draw_pill(526, 10, 122, 44, ds_hdr->playing ? "DRUMS*" : "DRUMS", 2,
              s_page == PAGE_DRUMS ? COL_PANEL2 : (ds_hdr->playing ? COL_EMERALD : COL_BG),
              s_page == PAGE_DRUMS ? COL_EMERALD : (ds_hdr->playing ? COL_BG : COL_MUTED),
              (s_page == PAGE_DRUMS || ds_hdr->playing) ? COL_EMERALD : COL_BORDER);

    /* Live USB Audio Badge */
    char ustr[32];
    if (ust && ust->streaming) {
        snprintf(ustr, sizeof(ustr), "USB: %.16s", ust->product_name);
        draw_pill(658, 10, 252, 44, ustr, 1, COL_BG, COL_EMERALD, COL_EMERALD);
    } else {
        draw_pill(658, 10, 252, 44, "USB: WAIT GUITAR", 1, COL_BG, COL_AMBER, COL_AMBER);
    }

    draw_pill(920, 10, 118, 44, "FREEZE", 2,
              p->freeze ? COL_CYAN : COL_PANEL2,
              p->freeze ? COL_BG : COL_MUTED,
              p->freeze ? COL_TEXT : COL_BORDER);
    draw_pill(1048, 10, 118, 44, "BYPASS", 2,
              p->bypass ? COL_ROSE : COL_PANEL2,
              p->bypass ? COL_TEXT : COL_MUTED,
              p->bypass ? COL_TEXT : COL_BORDER);
    p4_settings_draw_button(1176, 10, 90, 44, &s_set_theme);

    /* ── PAGE 0: SYNTH PERFORMANCE VIEW ── */
    if (s_page == PAGE_SYNTH) {
        /* Engine Banner Strip (y = 74..148) */
        draw_pill(20, 76, 130, 70, "< PREV", 2, COL_PANEL, COL_TEXT, COL_BORDER);
        p4_gfx_fill_round_rect(164, 76, 952, 70, 8, COL_PANEL);
        p4_gfx_round_rect(164, 76, 952, 70, 8, bcol);
        char title[64];
        snprintf(title, sizeof(title), "#%02u  %s", (unsigned)(eng + 1), m->name);
        p4_gfx_text_trans(188, 88, title, COL_TEXT, 3);
        p4_gfx_text_trans(188, 122, m->short_desc, COL_MUTED, 1);
        draw_pill(948, 90, 148, 42, bank_name((uint8_t)m->bank), 2, COL_PANEL2, bcol, bcol);
        draw_pill(1130, 76, 130, 70, "NEXT >", 2, COL_PANEL, COL_TEXT, COL_BORDER);

        /* Compact Level Meters & Telemetry Strip (y = 156..204, no oscilloscope overhead) */
        p4_gfx_fill_round_rect(20, 156, 1240, 48, 8, COL_PANEL);
        p4_gfx_round_rect(20, 156, 1240, 48, 8, COL_BORDER);
        float dp = tel ? fminf(1.0f, tel->dry_peak) : 0.0f;
        float wp = tel ? fminf(1.0f, tel->wet_peak) : 0.0f;

        p4_gfx_text_trans(36, 174, "DRY IN", COL_CYAN, 2);
        p4_gfx_fill_round_rect(134, 170, 310, 20, 4, COL_BG);
        if ((int)(dp * 304.0f) > 2) p4_gfx_fill_round_rect(137, 173, (int)(dp * 304.0f), 14, 3, COL_CYAN);

        p4_gfx_text_trans(472, 174, "OUT", COL_AMBER, 2);
        p4_gfx_fill_round_rect(534, 170, 310, 20, 4, COL_BG);
        if ((int)(wp * 304.0f) > 2) p4_gfx_fill_round_rect(537, 173, (int)(wp * 304.0f), 14, 3, COL_AMBER);

        char stats[64];
        snprintf(stats, sizeof(stats), "GATE:%-4s  DSP:%4.1f%%  XR:%lu",
                 (tel && tel->gate_open > 0.3f) ? "OPEN" : "SHUT",
                 ast ? ast->cpu_load_pct : 0.0f,
                 ast ? (unsigned long)ast->xruns : 0UL);
        p4_gfx_text_trans(876, 174, stats, COL_MUTED, 2);

        /* 8 Large Touch Rotary Knobs (2 rows x 4 cols, 298x240 each) */
        const char *lbl[8] = {
            m->p_label[0], m->p_label[1], m->p_label[2], m->p_label[3],
            "DRY / WET", "NOISE GATE", "TAPE DELAY", "FDN REVERB"
        };
        float val[8] = { p->p[0], p->p[1], p->p[2], p->p[3], p->mix, p->gate, p->dly_mix, p->rev_mix };
        uint16_t acc[8] = { bcol, bcol, bcol, bcol, COL_CYAN, COL_EMERALD, COL_AMBER, COL_PURPLE };

        for (int k = 0; k < 8; k++) {
            int r = k / 4, c = k % 4;
            int kx = 20 + c * 314;
            int ky = (r == 0) ? 216 : 468;
            char vt[20];
            snprintf(vt, sizeof(vt), "%3d%%", (int)(val[k] * 100.0f + 0.5f));
            draw_knob(kx, ky, 298, 240, lbl[k], vt, val[k], acc[k], s_drag_knob == k);
        }
    }

    /* ── PAGE 1: 56 FX BANK SELECTOR (7 Banks x 8 Engines) ── */
    else if (s_page == PAGE_BANKS) {
        const char *btabs[7] = {
            "ANALOG", "FILTER", "PITCH", "MOD/FX", "CHIP", "AMBIENT", "INDUST"
        };
        for (int b = 0; b < GSYNTH_NUM_BANKS; b++) {
            uint16_t c = bank_color((uint8_t)b);
            bool sel = (s_bank_view == (uint8_t)b);
            draw_pill(20 + b * 178, 78, 170, 56, btabs[b], 2,
                      sel ? c : COL_PANEL, sel ? COL_BG : c, c);
        }

        uint16_t c = bank_color(s_bank_view);
        for (int i = 0; i < 8; i++) {
            uint8_t idx = (uint8_t)(s_bank_view * 8 + i);
            const gsynth_engine_meta_t *em = gsynth_get_meta(idx);
            int r = i / 4, col = i % 4;
            int bx = 20 + col * 314;
            int by = 152 + r * 276;
            bool cur = (idx == eng);

            p4_gfx_fill_round_rect(bx, by, 298, 258, 10, cur ? COL_PANEL2 : COL_PANEL);
            p4_gfx_round_rect(bx, by, 298, 258, 10, cur ? c : COL_BORDER);
            if (cur) p4_gfx_round_rect(bx + 1, by + 1, 296, 256, 9, c);

            char num[16];
            snprintf(num, sizeof(num), "#%02u", (unsigned)(idx + 1));
            draw_pill(bx + 16, by + 16, 68, 34, num, 2, cur ? c : COL_BG, cur ? COL_BG : c, c);
            if (cur) draw_pill(bx + 190, by + 16, 92, 34, "ACTIVE", 1, c, COL_BG, COL_TEXT);

            p4_gfx_text_trans(bx + 18, by + 76, em->name, COL_TEXT, 2);
            p4_gfx_text_trans(bx + 18, by + 114, em->short_desc, COL_MUTED, 1);

            /* Show the 4 custom knob names for this engine */
            char kp[64];
            snprintf(kp, sizeof(kp), "%s | %s", em->p_label[0], em->p_label[1]);
            p4_gfx_text_trans(bx + 18, by + 178, kp, c, 1);
            snprintf(kp, sizeof(kp), "%s | %s", em->p_label[2], em->p_label[3]);
            p4_gfx_text_trans(bx + 18, by + 204, kp, c, 1);
        }
    }

    /* ── PAGE 2: DELAY & REVERB STUDIO RACK + SD RIG PRESETS ── */
    else if (s_page == PAGE_SPACE) {
        draw_pill(20, 76, 110, 52, "SD RIGS", 2, COL_PANEL2, COL_AMBER, COL_BORDER);
        for (int s = 0; s < 8; s++) {
            char sl[8];
            snprintf(sl, sizeof(sl), "R%d", s + 1);
            bool sel = (s_rig_slot == (uint8_t)s);
            draw_pill(138 + s * 80, 76, 72, 52, sl, 2,
                      sel ? COL_CYAN : COL_PANEL, sel ? COL_BG : COL_TEXT, sel ? COL_TEXT : COL_BORDER);
        }
        draw_pill(788, 76, 150, 52, "LOAD RIG", 2, COL_PANEL2, COL_EMERALD, COL_EMERALD);
        draw_pill(948, 76, 150, 52, "SAVE RIG", 2, COL_PANEL2, COL_AMBER, COL_AMBER);
        if (s_rig_msg_ttl > 0) {
            s_rig_msg_ttl--;
            draw_pill(1108, 76, 152, 52, s_rig_msg, 1, COL_PANEL, COL_CYAN, COL_CYAN);
        } else {
            draw_pill(1108, 76, 152, 52, "/sdcard/proj", 1, COL_BG, COL_MUTED, COL_BORDER);
        }

        const char *lbl[8] = {
            "INPUT GAIN", "NOISE GATE", "DELAY TIME", "DELAY FDBK",
            "DELAY MIX",  "REV SIZE",   "REV DAMP",   "REVERB MIX"
        };
        float val[8] = {
            p->in_gain, p->gate, p->dly_time, p->dly_fb,
            p->dly_mix, p->rev_size, p->rev_damp, p->rev_mix
        };
        uint16_t acc[8] = {
            COL_CYAN, COL_EMERALD, COL_AMBER, COL_AMBER,
            COL_AMBER, COL_PURPLE, COL_PURPLE, COL_PURPLE
        };

        for (int k = 0; k < 8; k++) {
            int r = k / 4, c = k % 4;
            int kx = 20 + c * 314;
            int ky = (r == 0) ? 142 : 430;
            char vt[24];
            if (k == 0) {
                snprintf(vt, sizeof(vt), "%.1fX", 0.5f + val[k] * 3.5f);
            } else if (k == 2) {
                snprintf(vt, sizeof(vt), "%dms", (int)(40.0f + val[k] * 1160.0f));
            } else {
                snprintf(vt, sizeof(vt), "%3d%%", (int)(val[k] * 100.0f + 0.5f));
            }
            draw_knob(kx, ky, 298, 272, lbl[k], vt, val[k], acc[k], s_drag_knob == k);
        }
    }

    /* ── PAGE 3: 16-VOICE x 16-STEP DRUM SEQUENCER ── */
    else if (s_page == PAGE_DRUMS) {
        const strata_drums_state_t *ds = strata_drums_state();
        uint16_t kcol = bank_color(ds->kit);

        /* Control Strip (y = 74..134) */
        draw_pill(20, 76, 130, 56, ds->playing ? "STOP" : "PLAY", 2,
                  ds->playing ? COL_ROSE : COL_EMERALD, COL_BG, COL_TEXT);

        char tmp[32];
        draw_pill(162, 76, 50, 56, "-", 2, COL_PANEL, COL_TEXT, COL_BORDER);
        snprintf(tmp, sizeof(tmp), "%3d BPM", (int)(ds->bpm + 0.5f));
        draw_pill(216, 76, 120, 56, tmp, 2, COL_PANEL2, COL_CYAN, COL_BORDER);
        draw_pill(340, 76, 50, 56, "+", 2, COL_PANEL, COL_TEXT, COL_BORDER);

        draw_pill(402, 76, 50, 56, "-", 2, COL_PANEL, COL_TEXT, COL_BORDER);
        snprintf(tmp, sizeof(tmp), "VOL %d%%", (int)(ds->volume * 100.0f + 0.5f));
        draw_pill(456, 76, 120, 56, tmp, 2, COL_PANEL2, COL_AMBER, COL_BORDER);
        draw_pill(580, 76, 50, 56, "+", 2, COL_PANEL, COL_TEXT, COL_BORDER);

        snprintf(tmp, sizeof(tmp), "KIT: %s", strata_drums_kit_name(ds->kit));
        draw_pill(642, 76, 200, 56, tmp, 2, COL_PANEL, kcol, kcol);
        draw_pill(852, 76, 120, 56, "PRESET", 2, COL_PANEL2, COL_TEXT, COL_CYAN);
        draw_pill(982, 76, 100, 56, "CLEAR", 2, COL_PANEL2, COL_ROSE, COL_BORDER);
        draw_pill(1092, 76, 168, 56, s_drum_half == 0 ? "VOICES 1-8" : "VOICES 9-16", 2,
                  kcol, COL_BG, COL_TEXT);

        /* 8 x 16 Interactive Step Grid (y = 148..708) */
        for (int row = 0; row < 8; row++) {
            uint8_t v = (uint8_t)(s_drum_half * 8 + row);
            int ry = 148 + row * 70;

            /* Left Voice Audition Pad */
            draw_pill(20, ry, 128, 60, strata_drums_voice_name(v), 2,
                      COL_PANEL, kcol, COL_BORDER);

            /* 16 Step Pads */
            for (int step = 0; step < STRATA_DRUM_STEPS; step++) {
                int sx = 158 + step * 69;
                bool on = (ds->steps[v][step] != 0);
                bool playhead = (ds->playing && ds->cur_step == (uint8_t)step);
                bool beat = ((step & 3) == 0);
                uint16_t bg = on ? kcol : (beat ? COL_PANEL2 : COL_PANEL);
                uint16_t brd = playhead ? COL_TEXT : (on ? COL_TEXT : COL_BORDER);
                p4_gfx_fill_round_rect(sx, ry, 63, 60, 6, bg);
                p4_gfx_round_rect(sx, ry, 63, 60, 6, brd);
                if (playhead) {
                    p4_gfx_round_rect(sx + 1, ry + 1, 61, 58, 5, COL_CYAN);
                }
            }
        }
    }

    p4_display_flush(false);
}
