#include "p4synth/p4_battery.h"
#include "p4synth/p4_display.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "esp_timer.h"

static p4_battery_ops_t  s_ops = {0};
static void             *s_ctx = NULL;
static bool              s_has_drv = false;
static p4_battery_info_t s_cached = {0};
static float             s_low_pct = 20.0f;
static float             s_crit_pct = 8.0f;

void p4_battery_info_init(p4_battery_info_t *info)
{
    if (!info) return;
    memset(info, 0, sizeof(*info));
    info->state = P4_BATT_UNKNOWN;
    info->current_ma = P4_BATT_CURRENT_UNKNOWN;
    info->power_mw = P4_BATT_POWER_UNKNOWN;
    info->soc_pct = -1.0f;
    info->temp_c = NAN;
    info->time_to_empty_min = -1;
    info->time_to_full_min = -1;
    info->driver_name = NULL;
}

esp_err_t p4_battery_register_driver(const p4_battery_ops_t *ops, void *user_ctx)
{
    if (!ops || !ops->read) return ESP_ERR_INVALID_ARG;
    if (s_has_drv && s_ops.deinit) {
        s_ops.deinit(s_ctx);
    }
    s_ops = *ops;
    s_ctx = user_ctx;
    s_has_drv = true;
    p4_battery_info_init(&s_cached);
    s_cached.driver_name = s_ops.name;
    return ESP_OK;
}

void p4_battery_unregister_driver(void)
{
    if (s_has_drv && s_ops.deinit) {
        s_ops.deinit(s_ctx);
    }
    memset(&s_ops, 0, sizeof(s_ops));
    s_ctx = NULL;
    s_has_drv = false;
    p4_battery_info_init(&s_cached);
}

bool p4_battery_has_driver(void)
{
    return s_has_drv;
}

void p4_battery_set_thresholds(float low_pct, float critical_pct)
{
    if (low_pct < 5.0f) low_pct = 5.0f;
    if (low_pct > 50.0f) low_pct = 50.0f;
    if (critical_pct < 1.0f) critical_pct = 1.0f;
    if (critical_pct >= low_pct) critical_pct = low_pct - 2.0f;
    s_low_pct = low_pct;
    s_crit_pct = critical_pct;
}

static void normalize_and_cache(const p4_battery_info_t *in)
{
    p4_battery_info_t info = *in;
    if (!info.driver_name && s_has_drv) {
        info.driver_name = s_ops.name;
    }
    if (info.timestamp_us == 0) {
        info.timestamp_us = (uint64_t)esp_timer_get_time();
    }
    if (info.soc_pct < 0.0f && info.present && info.voltage_mv > 0) {
        info.soc_pct = p4_battery_lipo_1s_mv_to_soc(info.voltage_mv);
    }
    if (info.soc_pct > 100.0f) info.soc_pct = 100.0f;

    if (info.power_mw == P4_BATT_POWER_UNKNOWN &&
        info.current_ma != P4_BATT_CURRENT_UNKNOWN &&
        info.voltage_mv > 0) {
        info.power_mw = ((int32_t)info.voltage_mv * (int32_t)info.current_ma) / 1000;
    }

    if (info.present && info.state == P4_BATT_DISCHARGING) {
        if (info.soc_pct >= 0.0f) {
            info.low_battery = (info.soc_pct <= s_low_pct);
            info.critical_battery = (info.soc_pct <= s_crit_pct);
        } else if (info.voltage_mv > 0) {
            info.low_battery = (info.voltage_mv <= 3450);
            info.critical_battery = (info.voltage_mv <= 3300);
        }
    } else {
        info.low_battery = false;
        info.critical_battery = false;
    }

    s_cached = info;
}

esp_err_t p4_battery_poll(p4_battery_info_t *out)
{
    if (!s_has_drv || !s_ops.read) {
        if (out) p4_battery_info_init(out);
        return ESP_ERR_NOT_FOUND;
    }
    p4_battery_info_t sample;
    p4_battery_info_init(&sample);
    sample.driver_name = s_ops.name;
    esp_err_t err = s_ops.read(s_ctx, &sample);
    if (err != ESP_OK) return err;

    normalize_and_cache(&sample);
    if (out) *out = s_cached;
    return ESP_OK;
}

void p4_battery_push_sample(const p4_battery_info_t *sample)
{
    if (!sample) return;
    normalize_and_cache(sample);
}

void p4_battery_get_cached(p4_battery_info_t *out)
{
    if (!out) return;
    if (!s_has_drv && s_cached.timestamp_us == 0) {
        p4_battery_info_init(out);
        return;
    }
    *out = s_cached;
}

/* ============================================================================
 * LiPo & ADC Helpers
 * ============================================================================ */

float p4_battery_lipo_1s_mv_to_soc(uint16_t voltage_mv)
{
    /* 12-point typical 1S LiPo (3.7V nominal / 4.2V max) discharge curve */
    static const uint16_t lut_mv[12] = {
        3000, 3300, 3500, 3600, 3680, 3730, 3780, 3840, 3920, 4000, 4100, 4200
    };
    static const float lut_soc[12] = {
        0.0f, 3.0f, 10.0f, 18.0f, 30.0f, 42.0f, 54.0f, 66.0f, 77.0f, 86.0f, 94.0f, 100.0f
    };

    if (voltage_mv <= lut_mv[0]) return 0.0f;
    if (voltage_mv >= lut_mv[11]) return 100.0f;

    for (int i = 0; i < 11; i++) {
        if (voltage_mv <= lut_mv[i + 1]) {
            float t = (float)(voltage_mv - lut_mv[i]) / (float)(lut_mv[i + 1] - lut_mv[i]);
            return lut_soc[i] + t * (lut_soc[i + 1] - lut_soc[i]);
        }
    }
    return 100.0f;
}

uint16_t p4_battery_adc_mv_to_vbat_mv(uint32_t adc_mv, uint32_t r_top_ohm, uint32_t r_bot_ohm)
{
    if (r_bot_ohm == 0) return (uint16_t)adc_mv;
    uint64_t num = (uint64_t)adc_mv * (uint64_t)(r_top_ohm + r_bot_ohm);
    uint32_t res = (uint32_t)((num + r_bot_ohm / 2U) / r_bot_ohm);
    return (res > 65535U) ? 65535U : (uint16_t)res;
}

float p4_battery_ema_filter(float prev, float sample, float alpha)
{
    if (alpha <= 0.0f) return prev;
    if (alpha >= 1.0f) return sample;
    return prev + alpha * (sample - prev);
}

const char *p4_battery_state_str(p4_battery_state_t state)
{
    switch (state) {
    case P4_BATT_DISCHARGING:   return "BAT";
    case P4_BATT_CHARGING:      return "CHG";
    case P4_BATT_FULL:          return "FULL";
    case P4_BATT_FAULT:         return "FLT";
    case P4_BATT_EXTERNAL_ONLY: return "USB";
    default:                    return "---";
    }
}

/* ============================================================================
 * RGB565 UI Widgets
 * ============================================================================ */

static uint16_t pick_batt_color(const p4_battery_info_t *info)
{
    const uint16_t c_green = p4_rgb565(52, 211, 153);
    const uint16_t c_cyan  = p4_rgb565(56, 189, 248);
    const uint16_t c_amber = p4_rgb565(251, 191, 36);
    const uint16_t c_red   = p4_rgb565(244, 63, 94);
    const uint16_t c_muted = p4_rgb565(132, 150, 182);

    if (!info || info->state == P4_BATT_UNKNOWN) return c_muted;
    if (info->state == P4_BATT_FAULT) return c_red;
    if (info->state == P4_BATT_CHARGING) return c_cyan;
    if (info->state == P4_BATT_FULL || info->state == P4_BATT_EXTERNAL_ONLY) return c_green;
    if (info->critical_battery || (info->soc_pct >= 0.0f && info->soc_pct <= 10.0f)) return c_red;
    if (info->low_battery || (info->soc_pct >= 0.0f && info->soc_pct <= 25.0f)) return c_amber;
    return c_green;
}

void p4_battery_draw_icon(int x, int y, int w, int h,
                          const p4_battery_info_t *info, uint16_t bg_col)
{
    if (w < 16 || h < 10) return;
    const uint16_t c_frame = p4_rgb565(203, 213, 225);
    const uint16_t c_white = p4_rgb565(248, 250, 252);
    const uint16_t c_fill  = pick_batt_color(info);

    int nub_w = (w >= 36) ? 4 : 3;
    int body_w = w - nub_w;
    int nub_h = h / 2;
    if (nub_h < 4) nub_h = 4;
    int nub_y = y + (h - nub_h) / 2;

    p4_gfx_fill_rect(x, y, body_w, h, bg_col);
    p4_gfx_rect(x, y, body_w, h, c_frame);
    p4_gfx_fill_rect(x + body_w, nub_y, nub_w, nub_h, c_frame);

    float pct = (info && info->soc_pct >= 0.0f) ? info->soc_pct : 0.0f;
    if (info && info->state == P4_BATT_EXTERNAL_ONLY) pct = 100.0f;
    if (pct > 100.0f) pct = 100.0f;

    int pad = 2;
    int inner_w = body_w - pad * 2;
    int inner_h = h - pad * 2;
    int fw = (int)((pct / 100.0f) * (float)inner_w + 0.5f);
    if (fw > 0 && inner_h > 0) {
        p4_gfx_fill_rect(x + pad, y + pad, fw, inner_h, c_fill);
    }

    /* Lightning bolt overlay when charging */
    if (info && info->state == P4_BATT_CHARGING && body_w >= 20 && h >= 12) {
        int cx = x + body_w / 2;
        int cy = y + h / 2;
        p4_gfx_line(cx + 2, y + 3, cx - 2, cy, c_white);
        p4_gfx_hline(cx - 2, cy, 5, c_white);
        p4_gfx_line(cx + 2, cy, cx - 2, y + h - 4, c_white);
    }
}

void p4_battery_draw_badge(int x, int y, int w, int h,
                           const p4_battery_info_t *info,
                           uint16_t panel_col, uint16_t border_col)
{
    if (w < 48 || h < 16) return;
    uint16_t col = pick_batt_color(info);
    p4_gfx_fill_rect(x, y, w, h, panel_col);
    p4_gfx_rect(x, y, w, h, (info && info->critical_battery) ? col : border_col);

    int scale = (h >= 28) ? 2 : 1;
    int ih = (scale == 2) ? 18 : 10;
    int iw = (scale == 2) ? 34 : 20;
    int ix = x + 6;
    int iy = y + (h - ih) / 2;
    p4_battery_draw_icon(ix, iy, iw, ih, info, panel_col);

    char txt[16];
    if (!info || info->state == P4_BATT_UNKNOWN) {
        snprintf(txt, sizeof(txt), "--%%");
    } else if (info->state == P4_BATT_EXTERNAL_ONLY) {
        snprintf(txt, sizeof(txt), "USB");
    } else if (info->soc_pct >= 0.0f) {
        snprintf(txt, sizeof(txt), "%3d%%", (int)(info->soc_pct + 0.5f));
    } else {
        snprintf(txt, sizeof(txt), "%.2fV", (double)info->voltage_mv * 0.001);
    }

    int tx = ix + iw + 8;
    int ty = y + (h - 8 * scale) / 2;
    p4_gfx_text(tx, ty, txt, col, panel_col, (uint8_t)scale);
}

void p4_battery_draw_detail_card(int x, int y, int w, int h,
                                 const p4_battery_info_t *info,
                                 uint16_t panel_col, uint16_t border_col)
{
    if (w < 240 || h < 120) return;
    const uint16_t c_bg    = p4_rgb565(8, 12, 22);
    const uint16_t c_white = p4_rgb565(241, 245, 249);
    const uint16_t c_muted = p4_rgb565(132, 150, 182);
    const uint16_t c_col   = pick_batt_color(info);

    p4_gfx_fill_rect(x, y, w, h, panel_col);
    p4_gfx_rect(x, y, w, h, border_col);

    /* Header row */
    p4_battery_draw_icon(x + 14, y + 12, 42, 22, info, panel_col);
    char hdr[40];
    snprintf(hdr, sizeof(hdr), "BATTERY  [%s]",
             info ? p4_battery_state_str(info->state) : "---");
    p4_gfx_text(x + 68, y + 15, hdr, c_white, panel_col, 2);

    /* SoC bar */
    float pct = (info && info->soc_pct >= 0.0f) ? info->soc_pct : 0.0f;
    if (pct > 100.0f) pct = 100.0f;
    int bx = x + 14, by = y + 46, bw = w - 28, bh = 22;
    p4_gfx_fill_rect(bx, by, bw, bh, c_bg);
    int fw = (int)((pct / 100.0f) * (float)(bw - 4));
    if (fw > 0) p4_gfx_fill_rect(bx + 2, by + 2, fw, bh - 4, c_col);
    p4_gfx_rect(bx, by, bw, bh, border_col);

    /* Metrics row 1: SoC & Voltage */
    char row1[48];
    if (!info || info->state == P4_BATT_UNKNOWN) {
        snprintf(row1, sizeof(row1), "NO TELEMETRY DRIVER REGISTERED");
        p4_gfx_text(x + 14, y + 82, row1, c_muted, panel_col, 2);
        return;
    }

    if (info->soc_pct >= 0.0f) {
        snprintf(row1, sizeof(row1), "SOC:%3d%%   VOLT:%.2fV",
                 (int)(info->soc_pct + 0.5f), (double)info->voltage_mv * 0.001);
    } else {
        snprintf(row1, sizeof(row1), "SOC: --    VOLT:%.2fV", (double)info->voltage_mv * 0.001);
    }
    p4_gfx_text(x + 14, y + 80, row1, c_col, panel_col, 2);

    /* Metrics row 2: Current & Power */
    char row2[48];
    if (info->current_ma != P4_BATT_CURRENT_UNKNOWN && info->power_mw != P4_BATT_POWER_UNKNOWN) {
        snprintf(row2, sizeof(row2), "CUR:%+dMA  PWR:%.2fW",
                 (int)info->current_ma, (double)info->power_mw * 0.001);
    } else if (info->current_ma != P4_BATT_CURRENT_UNKNOWN) {
        snprintf(row2, sizeof(row2), "CUR:%+dMA", (int)info->current_ma);
    } else {
        snprintf(row2, sizeof(row2), "USB:%s  DRV:%.14s",
                 info->usb_present ? "ON " : "OFF",
                 info->driver_name ? info->driver_name : "USER");
    }
    p4_gfx_text(x + 14, y + 108, row2, c_white, panel_col, 2);

    if (h >= 152 && !isnan(info->temp_c)) {
        char row3[36];
        snprintf(row3, sizeof(row3), "TEMP:%.1fC", (double)info->temp_c);
        p4_gfx_text(x + 14, y + 132, row3, c_muted, panel_col, 2);
    }
}
