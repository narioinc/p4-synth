#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_display_sinks.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_controls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "nvs_flash.h"
#include "nvs.h"

#define GSET_NVS_NS "p4_gset"

static bool  s_open       = false;
static float s_brightness = 0.85f;
static float s_volume     = 0.90f;
static float s_gain_norm  = 0.20f; /* 0..1 -> 1.0x..5.0x (default 1.8x) */
static bool  s_speaker_pa = true;

static bool  s_sd_tab     = false;
static size_t s_sd_page   = 0;
static p4_ota_slot_info_t  s_ota_slots[P4_OTA_MAX_SLOTS];
static size_t              s_ota_cnt = 0;
static p4_ota_sd_entry_t   s_sd_fws[P4_OTA_SD_MAX_BINS];
static size_t              s_sd_cnt = 0;

static char  s_status_msg[56] = "DRAG SLIDERS OR TAP BUTTONS";
static int   s_drag_slider = -1;

/* Shared 2-step Fader / ADC Calibration Wizard state (persists to NVS "p4_hw_cal") */
#define CAL_MAX_CH 4
static bool   s_cal_mode     = false;
static int8_t s_cal_ch[CAL_MAX_CH];
static size_t s_cal_ch_cnt   = 0;
static int    s_cal_zero[CAL_MAX_CH];
static int    s_cal_full[CAL_MAX_CH];
static bool   s_cal_has_zero = false;
static bool   s_cal_has_full = false;

static void cal_enter(void)
{
    s_cal_mode = true;
    s_cal_has_zero = false;
    s_cal_has_full = false;
    s_cal_ch_cnt = p4_hw_adc_list_channels(s_cal_ch, CAL_MAX_CH);
    if (s_cal_ch_cnt == 0) {
        /* Fallback to P4-One default fader channels: GPIO 21 (CH5) & GPIO 22 (CH6) */
        s_cal_ch[0] = 5;
        s_cal_ch[1] = 6;
        s_cal_ch_cnt = 2;
    }
    snprintf(s_status_msg, sizeof(s_status_msg), "STEP 1: SLIDE FADERS TO 0%%, TAP CAPTURE 0%%");
}

static void apply_hw_settings(void)
{
    uint8_t bl = (uint8_t)(10.0f + s_brightness * 90.0f);
    if (bl > 100) bl = 100;
    p4_display_set_backlight(bl);
    p4_audio_set_volume((uint8_t)(s_volume * 100.0f));
    p4_audio_set_gain(1.0f + s_gain_norm * 4.0f);
    p4_audio_set_speaker_pa(s_speaker_pa);
}

static void save_to_nvs(void)
{
    nvs_handle_t h;
    if (nvs_open(GSET_NVS_NS, NVS_READWRITE, &h) != ESP_OK) {
        snprintf(s_status_msg, sizeof(s_status_msg), "NVS SAVE FAILED");
        return;
    }
    nvs_set_u16(h, "bl",   (uint16_t)(s_brightness * 1000.0f));
    nvs_set_u16(h, "vol",  (uint16_t)(s_volume * 1000.0f));
    nvs_set_u16(h, "gain", (uint16_t)(s_gain_norm * 1000.0f));
    nvs_set_u8(h,  "spk",  s_speaker_pa ? 1 : 0);
    nvs_commit(h);
    nvs_close(h);
    snprintf(s_status_msg, sizeof(s_status_msg), "GLOBAL SETTINGS SAVED TO NVS!");
}

void p4_settings_init(void)
{
    nvs_handle_t h;
    if (nvs_open(GSET_NVS_NS, NVS_READONLY, &h) == ESP_OK) {
        uint16_t v = 0;
        uint8_t spk = 1;
        if (nvs_get_u16(h, "bl", &v) == ESP_OK && v <= 1000)   s_brightness = (float)v * 0.001f;
        if (nvs_get_u16(h, "vol", &v) == ESP_OK && v <= 1000)  s_volume     = (float)v * 0.001f;
        if (nvs_get_u16(h, "gain", &v) == ESP_OK && v <= 1000) s_gain_norm  = (float)v * 0.001f;
        if (nvs_get_u8(h, "spk", &spk) == ESP_OK)              s_speaker_pa = (spk != 0);
        nvs_close(h);
    }
    apply_hw_settings();
}

void p4_settings_open(void)
{
    s_open = true;
    s_cal_mode = false;
    s_drag_slider = -1;
    s_ota_cnt = p4_ota_list_slots(s_ota_slots, P4_OTA_MAX_SLOTS);
    s_sd_cnt  = p4_ota_sd_list(s_sd_fws, P4_OTA_SD_MAX_BINS);
    if (s_sd_page * 3u >= s_sd_cnt) s_sd_page = 0;
    snprintf(s_status_msg, sizeof(s_status_msg), "GLOBAL SYSTEM SETTINGS");
}

void p4_settings_close(void)
{
    s_open = false;
    s_cal_mode = false;
    s_drag_slider = -1;
}

bool p4_settings_is_open(void)
{
    return s_open;
}

void p4_settings_draw_button(int x, int y, int w, int h, const p4_settings_theme_t *th)
{
    if (!th) return;
    p4_gfx_fill_round_rect(x, y, w, h, 4, th->panel2);
    p4_gfx_round_rect(x, y, w, h, 4, th->accent);
    /* Crisp vector gear icon on the left side of the button */
    int gx = x + 15;
    int gy = y + h / 2;
    p4_gfx_circle(gx, gy, 7, th->accent);
    p4_gfx_fill_circle(gx, gy, 3, th->panel2);
    p4_gfx_circle(gx, gy, 3, th->accent);
    p4_gfx_hline(gx - 9, gy, 3, th->accent);
    p4_gfx_hline(gx + 7, gy, 3, th->accent);
    p4_gfx_vline(gx, gy - 9, 3, th->accent);
    p4_gfx_vline(gx, gy + 7, 3, th->accent);
    p4_gfx_text_trans(x + 28, y + (h - 7) / 2, "SET", th->text, 1);
}

static void draw_btn(int x, int y, int w, int h, const char *lbl, int scale,
                     uint16_t bg, uint16_t fg, uint16_t brd)
{
    p4_gfx_fill_round_rect(x, y, w, h, 5, bg);
    p4_gfx_round_rect(x, y, w, h, 5, brd);
    if (lbl) {
        int tw = (int)strlen(lbl) * 6 * scale;
        int tx = x + (w - tw) / 2;
        if (tx < x + 6) tx = x + 6;
        int ty = y + (h - 7 * scale) / 2;
        p4_gfx_text_trans(tx, ty, lbl, fg, scale);
    }
}

void p4_settings_draw(const p4_settings_theme_t *th)
{
    if (!th) return;
    p4_gfx_clear(th->bg);

    /* Top Header Bar */
    p4_gfx_fill_rect(0, 0, 1280, 66, th->panel);
    p4_gfx_hline(0, 66, 1280, th->accent);
    p4_gfx_hline(0, 67, 1280, th->accent);

    p4_gfx_fill_round_rect(20, 12, 230, 42, 4, th->accent);
    p4_gfx_text_trans(34, 26, th->synth_title ? th->synth_title : "P4 SYNTH", th->text_on_accent, 2);
    p4_gfx_text_trans(270, 16, "GLOBAL SYSTEM SETTINGS", th->text, 2);
    p4_gfx_text_trans(270, 42, s_status_msg, th->accent2, 1);

    /* Top Bar Right Buttons */
    if (!s_cal_mode) {
        draw_btn(890, 12, 180, 42, "CAL FADERS", 1, th->panel2, th->accent2, th->accent2);
        draw_btn(1086, 12, 170, 42, "BACK TO SYNTH", 1, th->accent, th->text_on_accent, th->text);
    } else {
        draw_btn(1086, 12, 170, 42, "BACK TO SET", 1, th->accent, th->text_on_accent, th->text);
    }

    if (s_cal_mode) {
        /* 2-Step Shared NVS Fader / ADC Calibration Wizard */
        p4_gfx_text_trans(32, 86, "2-POINT FADER CALIBRATION (SAVED FOR ALL SYNTHS)", th->accent, 2);
        for (size_t i = 0; i < s_cal_ch_cnt; i++) {
            int y = 126 + (int)i * 136;
            int8_t ch = s_cal_ch[i];
            int gpio = 16 + (int)ch; /* ESP32-P4 ADC1_CH0..7 = GPIO 16..23 */
            int raw = p4_hw_adc_read_raw(ch, 8);
            uint16_t lo = 0, hi = 4095;
            bool has_cal = p4_hw_cal_load_adc(ch, &lo, &hi);
            float norm = 0.0f;
            if (raw >= 0 && hi != lo) {
                norm = (float)(raw - (int)lo) / (float)((int)hi - (int)lo);
                if (norm < 0.0f) norm = 0.0f;
                if (norm > 1.0f) norm = 1.0f;
            }

            p4_gfx_fill_round_rect(24, y, 764, 120, 6, th->panel);
            p4_gfx_round_rect(24, y, 764, 120, 6, th->border);

            char hdr[64], info[80];
            snprintf(hdr, sizeof(hdr), "FADER %u  (GPIO %d / ADC1_CH%d)", (unsigned)(i + 1), gpio, (int)ch);
            p4_gfx_text_trans(42, y + 14, hdr, th->text, 2);
            snprintf(hdr, sizeof(hdr), "RAW:%4d  %3d%%", raw >= 0 ? raw : 0, (int)(norm * 100.0f));
            p4_gfx_text_trans(580, y + 14, hdr, th->accent, 2);

            /* Live calibrated bar */
            int bx = 42, by = y + 48, bw = 728, bh = 30;
            p4_gfx_fill_round_rect(bx, by, bw, bh, 4, th->panel2);
            p4_gfx_round_rect(bx, by, bw, bh, 4, th->border);
            int fw = (int)(norm * (float)(bw - 8));
            if (fw > 2) p4_gfx_fill_round_rect(bx + 4, by + 4, fw, bh - 8, 3, th->accent2);

            if (has_cal) {
                snprintf(info, sizeof(info), "NVS CAL: [%u .. %u]   CAPTURED 0%%:%d  100%%:%d",
                         (unsigned)lo, (unsigned)hi,
                         s_cal_has_zero ? s_cal_zero[i] : -1,
                         s_cal_has_full ? s_cal_full[i] : -1);
            } else {
                snprintf(info, sizeof(info), "NVS CAL: DEFAULT [0 .. 4095]   CAPTURED 0%%:%d  100%%:%d",
                         s_cal_has_zero ? s_cal_zero[i] : -1,
                         s_cal_has_full ? s_cal_full[i] : -1);
            }
            p4_gfx_text_trans(42, y + 90, info, th->muted, 1);
        }

        /* Right Column Wizard Actions */
        draw_btn(820, 126, 436, 96, "1. CAPTURE 0% (BOTTOM)", 2,
                 s_cal_has_zero ? th->panel2 : th->accent,
                 s_cal_has_zero ? th->accent2 : th->text_on_accent, th->text);
        draw_btn(820, 242, 436, 96, "2. CAPTURE 100% (TOP)", 2,
                 s_cal_has_zero ? th->accent2 : th->panel2,
                 s_cal_has_zero ? th->text_on_accent : th->muted, th->border);
        draw_btn(820, 368, 436, 76, "RESET TO DEFAULT (0..4095)", 1,
                 th->danger, p4_rgb565(255, 255, 255), th->text);
        draw_btn(820, 588, 436, 86, "DONE / BACK TO SETTINGS", 2,
                 th->panel2, th->text, th->accent);
        return;
    }

    /* Left Column (x = 24..776): 3 Giant Global Sliders + Live Telemetry Card */
    const char *sl_lbl[3] = { "SCREEN BRIGHTNESS", "MASTER VOLUME", "OUTPUT GAIN BOOST" };
    const float sl_val[3] = { s_brightness, s_volume, s_gain_norm };
    char val_s[20];
    for (int i = 0; i < 3; i++) {
        int y = 94 + i * 144;
        p4_gfx_fill_round_rect(24, y, 754, 124, 6, th->panel);
        p4_gfx_round_rect(24, y, 754, 124, 6, th->border);
        p4_gfx_text_trans(42, y + 16, sl_lbl[i], th->text, 2);
        if (i == 2) {
            snprintf(val_s, sizeof(val_s), "%3.1fX", 1.0f + s_gain_norm * 4.0f);
        } else {
            snprintf(val_s, sizeof(val_s), "%3d%%", (int)(sl_val[i] * 100.0f));
        }
        p4_gfx_text_trans(680, y + 16, val_s, th->accent, 2);

        /* Slider Track */
        int bx = 42, by = y + 50, bw = 718, bh = 54;
        p4_gfx_fill_round_rect(bx, by, bw, bh, 4, th->panel2);
        p4_gfx_round_rect(bx, by, bw, bh, 4, th->border);
        int fw = (int)(sl_val[i] * (float)(bw - 8));
        if (fw > 2) p4_gfx_fill_round_rect(bx + 4, by + 4, fw, bh - 8, 3, i == 0 ? th->accent2 : th->accent);
        /* Thumb marker */
        int kx = bx + 4 + fw - 5;
        if (kx < bx + 4) kx = bx + 4;
        if (kx > bx + bw - 14) kx = bx + bw - 14;
        p4_gfx_fill_rect(kx, by + 2, 10, bh - 4, th->text);
    }

    /* Bottom-Left Telemetry Strip (y = 530..692) */
    p4_audio_stats_t astats = {0};
    p4_audio_get_stats(&astats);
    p4_sd_status_t sdst = {0};
    p4_sd_get_status(&sdst);

    p4_gfx_fill_round_rect(24, 530, 754, 162, 6, th->panel);
    p4_gfx_round_rect(24, 530, 754, 162, 6, th->border);
    p4_gfx_text_trans(42, 548, "SYSTEM TELEMETRY", th->accent, 2);

    char t1[64], t2[64], t3[64];
    snprintf(t1, sizeof(t1), "CORE 1 DSP: %4.1f%%  PEAK: %4.1f%%  XRUNS: %lu",
             astats.cpu_load_pct, astats.cpu_peak_pct, (unsigned long)astats.xruns);
    snprintf(t2, sizeof(t2), "AUDIO: %lu HZ / %u FRAMES   SPEAKER PA: %s",
             (unsigned long)astats.sample_rate, (unsigned)astats.block_frames,
             s_speaker_pa ? "ON" : "OFF");
    if (sdst.mounted) {
        snprintf(t3, sizeof(t3), "MICROSD: MOUNTED (%lu MB FREE)   SD FIRMWARES: %u",
                 (unsigned long)sdst.free_mb, (unsigned)s_sd_cnt);
    } else {
        snprintf(t3, sizeof(t3), "MICROSD: NOT MOUNTED");
    }
    p4_gfx_text_trans(42, 588, t1, th->text, 2);
    p4_gfx_text_trans(42, 622, t2, th->muted, 1);
    p4_gfx_text_trans(42, 650, t3, th->accent2, 1);

    /* Right Column (x = 804..1256): Hardware Actions + Flash OTA / SD Switcher */
    draw_btn(804, 94, 218, 66,
             s_speaker_pa ? "SPK PA: ON" : "SPK PA: OFF", 2,
             s_speaker_pa ? th->accent : th->panel2,
             s_speaker_pa ? th->text_on_accent : th->muted,
             s_speaker_pa ? th->text : th->border);

    draw_btn(1038, 94, 218, 66, "SAVE CFG", 2, th->accent2, th->text_on_accent, th->text);

    draw_btn(804, 176, 218, 66, "MIDI PANIC", 2, th->panel2, th->text, th->accent);
    draw_btn(1038, 176, 218, 66, "REBOOT", 2, th->danger, p4_rgb565(255, 255, 255), th->text);

    /* Multi-Slot Flash OTA + microSD Firmware Switcher (y = 260..692) */
    p4_gfx_fill_round_rect(804, 260, 452, 432, 6, th->panel);
    p4_gfx_round_rect(804, 260, 452, 432, 6, th->border);

    draw_btn(818, 274, 146, 36, "FLASH OTA", 1,
             !s_sd_tab ? th->accent : th->panel2,
             !s_sd_tab ? th->text_on_accent : th->muted, th->border);
    draw_btn(972, 274, 152, 36, "SD FIRMWARES", 1,
             s_sd_tab ? th->accent2 : th->panel2,
             s_sd_tab ? th->text_on_accent : th->muted, th->border);

    if (s_sd_tab) {
        draw_btn(1132, 274, 52, 36, "<", 2, th->panel2, th->text, th->border);
        draw_btn(1190, 274, 52, 36, ">", 2, th->panel2, th->text, th->border);
        if (s_sd_cnt == 0) {
            p4_gfx_text_trans(828, 360, "NO .BIN IN /sdcard/firmwares", th->muted, 1);
            p4_gfx_text_trans(828, 390, "UPLOAD VIA WEBUI OR MICROSD", th->muted, 1);
        } else {
            for (size_t row = 0; row < 5; row++) {
                size_t idx = s_sd_page * 5u + row;
                if (idx >= s_sd_cnt) break;
                int by = 326 + (int)row * 70;
                bool run = s_sd_fws[idx].running;
                bool fast = (s_sd_fws[idx].cached_slot >= 0);
                char lbl[40];
                snprintf(lbl, sizeof(lbl), "%.14s %s", s_sd_fws[idx].app_name,
                         run ? "[RUN]" : (fast ? "[FAST]" : "[SD]"));
                draw_btn(818, by, 424, 58, lbl, 2,
                         run ? th->accent : (fast ? th->accent2 : th->panel2),
                         (run || fast) ? th->text_on_accent : th->text,
                         run ? th->text : th->border);
            }
        }
    } else {
        for (size_t i = 0; i < P4_OTA_MAX_SLOTS; i++) {
            int by = 330 + (int)i * 112;
            bool valid = (i < s_ota_cnt && s_ota_slots[i].valid);
            bool run   = (valid && s_ota_slots[i].running);
            char lbl[40];
            if (valid) {
                snprintf(lbl, sizeof(lbl), "%s: %.14s%s", s_ota_slots[i].label,
                         s_ota_slots[i].app_name, run ? " *" : "");
            } else {
                snprintf(lbl, sizeof(lbl), "OTA %u: EMPTY", (unsigned)i);
            }
            draw_btn(818, by, 424, 92, lbl, 2,
                     run ? th->accent : (valid ? th->panel2 : th->bg),
                     run ? th->text_on_accent : (valid ? th->text : th->muted),
                     run ? th->text : th->border);
        }
    }
}

static void update_slider_at(int idx, int tx)
{
    float v = (float)(tx - 42) / 718.0f;
    if (v < 0.0f) v = 0.0f;
    if (v > 1.0f) v = 1.0f;
    if (idx == 0) {
        s_brightness = v;
        p4_display_set_backlight((uint8_t)(10.0f + s_brightness * 90.0f));
    } else if (idx == 1) {
        s_volume = v;
        p4_audio_set_volume((uint8_t)(s_volume * 100.0f));
    } else if (idx == 2) {
        s_gain_norm = v;
        p4_audio_set_gain(1.0f + s_gain_norm * 4.0f);
    }
}

bool p4_settings_handle_touch(const p4_touch_event_t *ev, const p4_settings_theme_t *th)
{
    if (!s_open || !ev) return false;
    int tx = ev->x, ty = ev->y;

    if (ev->type == P4_TOUCH_UP) {
        s_drag_slider = -1;
        return true;
    }

    if (ev->type == P4_TOUCH_MOVE) {
        if (s_drag_slider >= 0) update_slider_at(s_drag_slider, tx);
        return true;
    }

    if (ev->type == P4_TOUCH_DOWN) {
        /* Fader Calibration Wizard touch handling */
        if (s_cal_mode) {
            if ((ty <= 66 && tx >= 1070) || (tx >= 820 && tx <= 1256 && ty >= 588 && ty <= 674)) {
                s_cal_mode = false;
                snprintf(s_status_msg, sizeof(s_status_msg), "GLOBAL SYSTEM SETTINGS");
                return true;
            }
            if (tx >= 820 && tx <= 1256 && ty >= 126 && ty <= 222) {
                for (size_t i = 0; i < s_cal_ch_cnt; i++) {
                    s_cal_zero[i] = p4_hw_adc_read_raw(s_cal_ch[i], 16);
                }
                s_cal_has_zero = true;
                s_cal_has_full = false;
                snprintf(s_status_msg, sizeof(s_status_msg), "STEP 2: SLIDE FADERS TO 100%%, TAP CAPTURE 100%%");
                return true;
            }
            if (tx >= 820 && tx <= 1256 && ty >= 242 && ty <= 338) {
                if (!s_cal_has_zero) {
                    snprintf(s_status_msg, sizeof(s_status_msg), "CAPTURE 0%% FIRST!");
                    return true;
                }
                int saved = 0;
                for (size_t i = 0; i < s_cal_ch_cnt; i++) {
                    int full = p4_hw_adc_read_raw(s_cal_ch[i], 16);
                    s_cal_full[i] = full;
                    int zero = s_cal_zero[i];
                    int span = full - zero;
                    if (zero >= 0 && full >= 0 && abs(span) >= 400) {
                        int pad = abs(span) / 200;
                        if (pad < 8) pad = 8;
                        int lo = (span > 0) ? (zero + pad) : (zero - pad);
                        int hi = (span > 0) ? (full - pad) : (full + pad);
                        if (lo < 0) lo = 0;
                        if (lo > 4095) lo = 4095;
                        if (hi < 0) hi = 0;
                        if (hi > 4095) hi = 4095;
                        if (p4_hw_cal_save_adc(s_cal_ch[i], (uint16_t)lo, (uint16_t)hi) == ESP_OK) {
                            saved++;
                        }
                    }
                }
                s_cal_has_full = true;
                if (saved > 0) {
                    snprintf(s_status_msg, sizeof(s_status_msg), "CALIBRATED %d FADER(S) -> SAVED TO NVS!", saved);
                } else {
                    snprintf(s_status_msg, sizeof(s_status_msg), "SPAN TOO SMALL (<400) - CHECK WIRING!");
                }
                return true;
            }
            if (tx >= 820 && tx <= 1256 && ty >= 368 && ty <= 444) {
                p4_hw_cal_clear_all();
                s_cal_has_zero = false;
                s_cal_has_full = false;
                snprintf(s_status_msg, sizeof(s_status_msg), "FADER CALIBRATION RESET TO 0..4095");
                return true;
            }
            return true;
        }

        /* Top bar: CAL FADERS & Back to Synth */
        if (ty <= 66 && tx >= 890 && tx < 1074) {
            cal_enter();
            return true;
        }
        if (ty <= 66 && tx >= 1074) {
            p4_settings_close();
            return true;
        }

        /* Left Column: 3 Global Sliders */
        if (tx >= 24 && tx <= 778) {
            for (int i = 0; i < 3; i++) {
                int y0 = 94 + i * 144;
                if (ty >= y0 && ty <= y0 + 124) {
                    s_drag_slider = i;
                    update_slider_at(i, tx);
                    return true;
                }
            }
            return true;
        }

        /* Right Column Actions */
        if (tx >= 804 && tx <= 1256) {
            if (ty >= 94 && ty <= 160) {
                if (tx < 1030) {
                    s_speaker_pa = !s_speaker_pa;
                    p4_audio_set_speaker_pa(s_speaker_pa);
                    snprintf(s_status_msg, sizeof(s_status_msg),
                             s_speaker_pa ? "SPEAKER PA: ON" : "SPEAKER PA: OFF");
                } else {
                    save_to_nvs();
                }
                return true;
            }
            if (ty >= 176 && ty <= 242) {
                if (tx < 1030) {
                    if (th && th->on_panic) th->on_panic();
                    for (uint8_t n = 0; n < 128; n++) {
                        p4_event_t pev = { .type = P4_EVT_NOTE_OFF, .id = n, .value = 0.0f };
                        p4_audio_post_event(&pev);
                    }
                    snprintf(s_status_msg, sizeof(s_status_msg), "MIDI PANIC: ALL NOTES OFF");
                } else {
                    snprintf(s_status_msg, sizeof(s_status_msg), "REBOOTING P4...");
                    p4_ota_reboot();
                }
                return true;
            }

            /* OTA / SD Tabs */
            if (ty >= 266 && ty <= 318) {
                if (tx < 968) {
                    s_sd_tab = false;
                    s_ota_cnt = p4_ota_list_slots(s_ota_slots, P4_OTA_MAX_SLOTS);
                } else if (tx < 1128) {
                    s_sd_tab = true;
                    s_sd_cnt = p4_ota_sd_list(s_sd_fws, P4_OTA_SD_MAX_BINS);
                } else if (s_sd_tab && tx < 1188) {
                    if (s_sd_page > 0) s_sd_page--;
                } else if (s_sd_tab && tx >= 1188) {
                    if ((s_sd_page + 1u) * 5u < s_sd_cnt) s_sd_page++;
                }
                return true;
            }

            /* Firmware Slot Launch */
            if (s_sd_tab) {
                for (size_t row = 0; row < 5; row++) {
                    size_t idx = s_sd_page * 5u + row;
                    if (idx >= s_sd_cnt) break;
                    int by = 326 + (int)row * 70;
                    if (ty >= by && ty <= by + 58) {
                        snprintf(s_status_msg, sizeof(s_status_msg), "LOADING %.24s...", s_sd_fws[idx].filename);
                        p4_ota_sd_boot(s_sd_fws[idx].filename, NULL, NULL);
                        return true;
                    }
                }
            } else {
                for (size_t i = 0; i < P4_OTA_MAX_SLOTS; i++) {
                    int by = 330 + (int)i * 112;
                    if (ty >= by && ty <= by + 92 && i < s_ota_cnt && s_ota_slots[i].valid && !s_ota_slots[i].running) {
                        snprintf(s_status_msg, sizeof(s_status_msg), "BOOTING %.20s...", s_ota_slots[i].app_name);
                        p4_ota_switch_slot((uint8_t)i);
                        return true;
                    }
                }
            }
        }
    }
    return true;
}
