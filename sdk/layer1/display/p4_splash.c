#include "p4synth/p4_splash.h"
#include "p4synth/p4_display.h"

#include <math.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Vector drawing helpers (resolution-independent thickness) */
static void draw_thick_line(int x0, int y0, int x1, int y1, uint16_t col, int thick)
{
    p4_gfx_line(x0, y0, x1, y1, col);
    if (thick >= 2) {
        p4_gfx_line(x0 + 1, y0, x1 + 1, y1, col);
        p4_gfx_line(x0, y0 + 1, x1, y1 + 1, col);
    }
    if (thick >= 3) {
        p4_gfx_line(x0 - 1, y0, x1 - 1, y1, col);
        p4_gfx_line(x0, y0 - 1, x1, y1 - 1, col);
    }
}

static void draw_poly_circle(int cx, int cy, int r, int segs, uint16_t col, int thick)
{
    int px = cx + r, py = cy;
    for (int i = 1; i <= segs; i++) {
        float a = (2.0f * (float)M_PI * (float)i) / (float)segs;
        int nx = cx + (int)(cosf(a) * (float)r);
        int ny = cy + (int)(sinf(a) * (float)r);
        draw_thick_line(px, py, nx, ny, col, thick);
        px = nx;
        py = ny;
    }
}

static void draw_centered_text(int cx, int y, const char *txt, uint16_t fg, uint16_t bg, int scale)
{
    if (!txt || !txt[0]) return;
    int tw = (int)strlen(txt) * 6 * scale;
    p4_gfx_text(cx - tw / 2, y, txt, fg, bg, scale);
}

static void draw_art_nova(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t c3 = p4_rgb565(251, 191, 36);
    uint16_t dim = p4_rgb565(32, 48, 82);
    draw_poly_circle(cx, cy, r, 48, dim, 1);
    draw_poly_circle(cx, cy, (r * 3) / 4, 36, c2, t);

    /* 8-ray cosmic nova star rotating gently with boot progress */
    float rot = p * 0.45f;
    for (int i = 0; i < 8; i++) {
        float a = rot + (float)i * ((float)M_PI * 0.25f);
        float len = (i & 1) ? ((float)r * 0.62f) : ((float)r * 1.02f);
        int x1 = cx + (int)(cosf(a) * len);
        int y1 = cy + (int)(sinf(a) * len);
        draw_thick_line(cx, cy, x1, y1, (i & 1) ? c2 : c1, t);
    }

    /* Stereo analog wave across emblem center */
    int prev_x = cx - r, prev_y = cy;
    for (int i = 0; i <= 48; i++) {
        float u = (float)i / 48.0f;
        int x = (cx - r) + (int)(u * (float)(2 * r));
        float env = sinf(u * (float)M_PI);
        int y = cy - (int)(sinf(u * 4.0f * (float)M_PI + p * 6.0f) * env * (float)r * 0.42f);
        if (i > 0) draw_thick_line(prev_x, prev_y, x, y, c3, t);
        prev_x = x; prev_y = y;
    }
    int core = (r / 7) > 3 ? (r / 7) : 3;
    p4_gfx_fill_rect(cx - core, cy - core, core * 2, core * 2, p4_rgb565(241, 245, 249));
}

static void draw_art_chop(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t red = p4_rgb565(244, 63, 94);
    uint16_t dim = p4_rgb565(28, 42, 68);
    int w = (r * 12) / 5;
    int h = (r * 5) / 4;
    int x0 = cx - w / 2, y0 = cy - h / 2;
    p4_gfx_rect(x0, y0, w, h, dim);

    /* Drum-break transient peaks */
    int bars = 32;
    for (int i = 0; i < bars; i++) {
        float u = (float)i / (float)bars;
        float loc = fmodf(u * 4.0f, 1.0f);
        float amp = expf(-loc * 3.8f) * (0.65f + 0.35f * fabsf(sinf(u * 19.0f)));
        int bh = (int)(amp * (float)(h / 2 - 4));
        if (bh < 2) bh = 2;
        int bx = x0 + 4 + (i * (w - 8)) / bars;
        uint16_t col = ((float)i / (float)bars <= p) ? c1 : dim;
        p4_gfx_fill_rect(bx, cy - bh, (t >= 2) ? 4 : 2, bh * 2, col);
    }

    /* 4 vertical amber chop markers */
    for (int k = 1; k < 4; k++) {
        int mx = x0 + (k * w) / 4;
        draw_thick_line(mx, y0 + 2, mx, y0 + h - 2, c2, (t >= 2) ? 2 : 1);
    }

    /* Diagonal razor slice slash */
    int sl_off = (int)((1.0f - p) * (float)(r / 3));
    draw_thick_line(cx - r / 2 + sl_off, y0 - r / 5, cx + r / 2 - sl_off, y0 + h + r / 5, red, t + 1);
}

static void draw_art_granular(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t c3 = p4_rgb565(251, 191, 36);
    uint16_t dim = p4_rgb565(28, 44, 74);
    draw_poly_circle(cx, cy, r, 40, dim, 1);

    /* Hann bell-curve window envelope */
    int w = (r * 11) / 5;
    int px = cx - w / 2, py = cy + r / 2;
    for (int i = 1; i <= 40; i++) {
        float u = (float)i / 40.0f;
        float hann = 0.5f * (1.0f - cosf(2.0f * (float)M_PI * u));
        int nx = (cx - w / 2) + (int)(u * (float)w);
        int ny = (cy + r / 2) - (int)(hann * (float)r * 1.05f);
        draw_thick_line(px, py, nx, ny, c2, t);
        px = nx; py = ny;
    }

    /* 20 orbiting stereo grain particles */
    int gsz = (t >= 2) ? 7 : 3;
    for (int i = 0; i < 20; i++) {
        float a = (float)i * 2.39996f + p * 1.4f;
        float rad = (float)r * (0.20f + 0.72f * sqrtf((float)(i + 1) / 20.0f));
        int gx = cx + (int)(cosf(a) * rad);
        int gy = cy + (int)(sinf(a) * rad * 0.72f);
        uint16_t col = (i % 3 == 0) ? c3 : ((i & 1) ? c1 : c2);
        p4_gfx_fill_rect(gx - gsz / 2, gy - gsz / 2, gsz, gsz, col);
    }
}

static void draw_art_fm8(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t c3 = p4_rgb565(251, 191, 36);
    int ox[8], oy[8];
    for (int i = 0; i < 8; i++) {
        float a = -((float)M_PI * 0.5f) + (float)i * ((float)M_PI * 0.25f);
        ox[i] = cx + (int)(cosf(a) * (float)r * 0.88f);
        oy[i] = cy + (int)(sinf(a) * (float)r * 0.88f);
    }
    /* Modulation routing web */
    for (int i = 0; i < 8; i++) {
        draw_thick_line(ox[i], oy[i], ox[(i + 1) & 7], oy[(i + 1) & 7], c2, 1);
        draw_thick_line(ox[i], oy[i], ox[(i + 3) & 7], oy[(i + 3) & 7], p4_rgb565(34, 54, 88), 1);
    }
    /* Glowing FM phase-modulated carrier wave inside octagon */
    int w = r;
    int px = cx - w / 2, py = cy;
    for (int i = 1; i <= 36; i++) {
        float u = (float)i / 36.0f;
        float fm = sinf(u * 4.0f * (float)M_PI + 2.2f * p * sinf(u * 12.0f * (float)M_PI));
        int nx = (cx - w / 2) + (int)(u * (float)w);
        int ny = cy - (int)(fm * (float)r * 0.34f);
        draw_thick_line(px, py, nx, ny, c3, t);
        px = nx; py = ny;
    }
    /* 8 Operator nodes (2 green carriers, 6 cyan modulators) */
    int nsz = (t >= 2) ? 16 : 6;
    for (int i = 0; i < 8; i++) {
        uint16_t col = (i < 2) ? c1 : c2;
        p4_gfx_fill_rect(ox[i] - nsz / 2, oy[i] - nsz / 2, nsz, nsz, p4_rgb565(14, 22, 38));
        p4_gfx_rect(ox[i] - nsz / 2, oy[i] - nsz / 2, nsz, nsz, col);
    }
}

static void draw_art_studio(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t c3 = p4_rgb565(251, 191, 36);
    /* Outer geometric diamond prism */
    draw_thick_line(cx, cy - r, cx + r, cy, c2, t);
    draw_thick_line(cx + r, cy, cx, cy + r, c2, t);
    draw_thick_line(cx, cy + r, cx - r, cy, c2, t);
    draw_thick_line(cx - r, cy, cx, cy - r, c2, t);

    /* 15-band harmonic FFT spectrum inside diamond */
    int n = 15;
    int bw = (t >= 2) ? 8 : 3;
    int span = (r * 7) / 5;
    for (int i = 0; i < n; i++) {
        float u = (float)i / (float)(n - 1);
        float bell = sinf(u * (float)M_PI);
        float h_n = bell * (0.45f + 0.55f * fabsf(sinf(u * 7.5f + p * 4.0f)));
        int bh = (int)(h_n * (float)r * 0.75f);
        int bx = (cx - span / 2) + (i * span) / (n - 1) - bw / 2;
        uint16_t col = (i % 5 == 0) ? c3 : c1;
        p4_gfx_fill_rect(bx, cy + r / 3 - bh, bw, bh, col);
    }
}

static void draw_art_groovebox(int cx, int cy, int r, float p, uint16_t c1, uint16_t c2, int t)
{
    uint16_t dim = p4_rgb565(34, 52, 82);
    draw_poly_circle(cx, cy, r, 32, dim, 1);

    /* Euclidean E(5,16) pentagon + E(4,16) diamond inscribed in 16-step ring */
    static const int e5[5] = { 0, 3, 6, 10, 13 };
    int sx[16], sy[16];
    for (int i = 0; i < 16; i++) {
        float a = -((float)M_PI * 0.5f) + (float)i * ((float)M_PI / 8.0f);
        sx[i] = cx + (int)(cosf(a) * (float)r * 0.90f);
        sy[i] = cy + (int)(sinf(a) * (float)r * 0.90f);
    }
    for (int i = 0; i < 5; i++) {
        int a = e5[i], b = e5[(i + 1) % 5];
        draw_thick_line(sx[a], sy[a], sx[b], sy[b], c1, t);
    }
    for (int i = 0; i < 4; i++) {
        int a = i * 4, b = ((i + 1) & 3) * 4;
        draw_thick_line(sx[a], sy[a], sx[b], sy[b], c2, t);
    }
    int active = (int)(p * 15.99f);
    int dsz = (t >= 2) ? 12 : 5;
    for (int i = 0; i < 16; i++) {
        uint16_t col = (i == active) ? p4_rgb565(251, 191, 36) : ((i % 4 == 0) ? c2 : dim);
        p4_gfx_fill_rect(sx[i] - dsz / 2, sy[i] - dsz / 2, dsz, dsz, col);
    }
}

void p4_splash_show(const p4_splash_config_t *cfg)
{
    if (!cfg) return;
    int w = (int)p4_display_width();
    int h = (int)p4_display_height();
    if (w < 64 || h < 64) return;

    bool hd = (w >= 800);
    uint16_t bg     = p4_rgb565(8, 12, 22);
    uint16_t panel  = p4_rgb565(16, 24, 42);
    uint16_t brd    = p4_rgb565(46, 68, 108);
    uint16_t white  = p4_rgb565(241, 245, 249);
    uint16_t muted  = p4_rgb565(138, 158, 192);
    uint16_t c1     = cfg->accent_col  ? cfg->accent_col  : p4_rgb565(56, 189, 248);
    uint16_t c2     = cfg->accent2_col ? cfg->accent2_col : p4_rgb565(167, 139, 250);

    uint32_t dur_ms = cfg->duration_ms ? cfg->duration_ms : 1000U;
    const int steps = hd ? 10 : 6;
    uint32_t step_ms = dur_ms / (uint32_t)steps;
    if (step_ms < 20U) step_ms = 20U;

    int cx = w / 2;
    int art_cy = hd ? (h * 38) / 100 : (h * 35) / 100;
    int art_r  = hd ? 145 : 46;
    int thick  = hd ? 3 : 1;

    for (int s = 1; s <= steps; s++) {
        float prog = (float)s / (float)steps;
        p4_gfx_clear(bg);

        /* Subtle outer tech frame */
        int pad = hd ? 20 : 6;
        p4_gfx_rect(pad, pad, w - pad * 2, h - pad * 2, brd);
        if (hd) {
            p4_gfx_fill_rect(pad, pad, 90, 4, c1);
            p4_gfx_fill_rect(w - pad - 90, h - pad - 4, 90, 4, c2);
        }

        /* Procedural Vector Art Emblem */
        switch (cfg->theme) {
            case P4_SPLASH_NOVA:      draw_art_nova(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_CHOP:      draw_art_chop(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_GRANULAR:  draw_art_granular(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_FM8:       draw_art_fm8(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_STUDIO:    draw_art_studio(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_GROOVEBOX: draw_art_groovebox(cx, art_cy, art_r, prog, c1, c2, thick); break;
            case P4_SPLASH_CUSTOM:
                if (cfg->custom_cb) cfg->custom_cb(cx, art_cy, art_r, prog, cfg->custom_ctx);
                break;
            default: break;
        }

        /* Title & Subtitle */
        int title_y = hd ? (h * 66) / 100 : (h * 64) / 100;
        int sub_y   = hd ? (h * 75) / 100 : (h * 75) / 100;
        draw_centered_text(cx, title_y, cfg->title ? cfg->title : "P4-1 SYNTH", white, bg, hd ? 5 : 2);
        if (cfg->subtitle) {
            draw_centered_text(cx, sub_y, cfg->subtitle, c1, bg, hd ? 2 : 1);
        }

        /* Animated Boot Progress Bar */
        int bw = hd ? 560 : 168;
        int bh = hd ? 16 : 8;
        int bx = cx - bw / 2;
        int by = hd ? (h * 84) / 100 : (h * 84) / 100;
        p4_gfx_fill_rect(bx, by, bw, bh, panel);
        int fw = (int)(prog * (float)(bw - 4));
        if (fw > 0) p4_gfx_fill_rect(bx + 2, by + 2, fw, bh - 4, c1);
        p4_gfx_rect(bx, by, bw, bh, brd);

        /* Footer version/SDK badge */
        const char *ver = cfg->version ? cfg->version : "P4-1 LAYER 1 SDK";
        draw_centered_text(cx, hd ? (h * 90) / 100 : (h * 91) / 100, ver, muted, bg, hd ? 2 : 1);

        p4_display_present();
        vTaskDelay(pdMS_TO_TICKS(step_ms));
    }
}
