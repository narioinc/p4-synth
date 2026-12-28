/**
 * @file p4_wasm_platform.c
 * @brief Layer 1 SDK WebAssembly (Emscripten) Platform Backend.
 *
 * Replaces ONLY the ESP32-P4 hardware-bound Layer 1 drivers (I2S/ES8311 audio,
 * MIPI-DSI/SPI display sinks, GT9271 touch, USB-HS MIDI host, GPIO/I2C scanner,
 * SDMMC/NVS/OTA/SDIO) so unmodified Layer 1 synth firmwares compile and run
 * interactively in any modern browser with Web Audio + Web MIDI + Canvas touch.
 */

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>
#include <dirent.h>
#include <sys/stat.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#define EMSCRIPTEN_KEEPALIVE
#endif

#include "esp_err.h"
#include "esp_timer.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_diag.h"

/* ============================================================================
 * 1. Top-Level SDK Bootstrap (p4synth.h) & Diag/OTA Stubs
 * ============================================================================ */
esp_err_t p4synth_init(const p4synth_config_t *config)
{
    (void)config;
    p4_fastmath_init();
    return ESP_OK;
}

const char *p4synth_version_string(void) { return "0.2.0-wasm"; }
esp_err_t p4_diag_start(void) { return ESP_OK; }

size_t p4_ota_list_slots(p4_ota_slot_info_t *out, size_t max_slots)
{
    if (!out || max_slots == 0) return 0;
    memset(&out[0], 0, sizeof(out[0]));
    snprintf(out[0].label, sizeof(out[0].label), "wasm");
    snprintf(out[0].app_name, sizeof(out[0].app_name), "p4-wasm-preview");
    snprintf(out[0].version, sizeof(out[0].version), "web");
    out[0].valid = true;
    out[0].running = true;
    return 1;
}
esp_err_t p4_ota_switch_slot(uint8_t slot_idx) { (void)slot_idx; return ESP_ERR_NOT_SUPPORTED; }
void p4_ota_reboot(void) {}
esp_err_t p4_ota_confirm_valid(void) { return ESP_OK; }

/* ============================================================================
 * 2. Audio Engine Bridge (p4_audio.h) -> Web Audio API
 * ============================================================================ */
#define WASM_EVT_CAP 128

static p4_audio_config_t s_acfg;
static bool              s_audio_running = false;
static float             s_audio_vol = 0.95f;
static float             s_audio_gain = 1.6f;
static p4_audio_stats_t  s_astats;
static float             s_in_l[P4_AUDIO_MAX_BLOCK_FRAMES];
static float             s_in_r[P4_AUDIO_MAX_BLOCK_FRAMES];
static p4_event_t        s_evt_q[WASM_EVT_CAP];
static uint32_t          s_evt_r = 0, s_evt_w = 0;

esp_err_t p4_audio_init(const p4_audio_config_t *config)
{
    if (!config) return ESP_ERR_INVALID_ARG;
    s_acfg = *config;
    s_audio_vol = (float)config->volume_pct / 100.0f;
    memset(&s_astats, 0, sizeof(s_astats));
    s_astats.sample_rate = config->sample_rate ? config->sample_rate : 48000U;
    s_astats.block_frames = config->block_frames ? config->block_frames : 64U;
    return ESP_OK;
}

esp_err_t p4_audio_start(void) { s_audio_running = true; return ESP_OK; }
esp_err_t p4_audio_stop(void)  { s_audio_running = false; return ESP_OK; }

esp_err_t p4_audio_set_volume(uint8_t volume_pct)
{
    if (volume_pct > 100) volume_pct = 100;
    s_audio_vol = (float)volume_pct / 100.0f;
    return ESP_OK;
}

esp_err_t p4_audio_set_speaker_pa(bool enable) { (void)enable; return ESP_OK; }
void p4_audio_set_gain(float gain) { s_audio_gain = (gain < 0.25f) ? 0.25f : ((gain > 6.0f) ? 6.0f : gain); }
float p4_audio_get_gain(void) { return s_audio_gain; }

bool p4_audio_post_event(const p4_event_t *evt)
{
    if (!evt) return false;
    uint32_t next = (s_evt_w + 1U) % WASM_EVT_CAP;
    if (next == s_evt_r) return false;
    s_evt_q[s_evt_w] = *evt;
    s_evt_w = next;
    return true;
}

void p4_audio_render_sliced(float *left, float *right, size_t num_frames,
                            const p4_event_t *events, size_t num_events,
                            p4_audio_event_fn_t on_event, p4_audio_span_fn_t render_span, void *ctx)
{
    for (size_t i = 0; i < num_events; i++) {
        if (on_event) on_event(&events[i], ctx);
    }
    if (render_span && num_frames > 0) render_span(left, right, num_frames, ctx);
}

void p4_audio_get_stats(p4_audio_stats_t *out)
{
    if (out) *out = s_astats;
}

const float *p4_audio_in_left(void)  { return s_in_l; }
const float *p4_audio_in_right(void) { return s_in_r; }

EMSCRIPTEN_KEEPALIVE
void p4_wasm_render_audio(float *out_l, float *out_r, int total_frames)
{
    if (!out_l || !out_r || total_frames <= 0) return;
    memset(out_l, 0, (size_t)total_frames * sizeof(float));
    memset(out_r, 0, (size_t)total_frames * sizeof(float));
    if (!s_audio_running || !s_acfg.render_cb) return;

    int64_t t0 = esp_timer_get_time();
    int done = 0;
    while (done < total_frames) {
        int chunk = total_frames - done;
        if (chunk > P4_AUDIO_MAX_BLOCK_FRAMES) chunk = P4_AUDIO_MAX_BLOCK_FRAMES;

        p4_event_t evs[32];
        size_t nevs = 0;
        while (s_evt_r != s_evt_w && nevs < 32) {
            evs[nevs++] = s_evt_q[s_evt_r];
            s_evt_r = (s_evt_r + 1U) % WASM_EVT_CAP;
        }

        s_acfg.render_cb(out_l + done, out_r + done, (size_t)chunk, evs, nevs, s_acfg.user_ctx);
        done += chunk;
        s_astats.blocks_rendered++;
    }

    float g = s_audio_vol * s_audio_gain;
    float pk_l = 0.0f, pk_r = 0.0f;
    for (int i = 0; i < total_frames; i++) {
        float l = tanhf(out_l[i] * g);
        float r = tanhf(out_r[i] * g);
        out_l[i] = l;
        out_r[i] = r;
        float al = fabsf(l), ar = fabsf(r);
        if (al > pk_l) pk_l = al;
        if (ar > pk_r) pk_r = ar;
    }
    s_astats.peak_l = pk_l;
    s_astats.peak_r = pk_r;
    double elapsed_us = (double)(esp_timer_get_time() - t0);
    double budget_us  = (double)total_frames * 1000000.0 / (double)(s_astats.sample_rate ? s_astats.sample_rate : 48000U);
    float pct = (float)(100.0 * elapsed_us / (budget_us > 1.0 ? budget_us : 1.0));
    s_astats.cpu_load_pct = s_astats.cpu_load_pct * 0.8f + pct * 0.2f;
    if (pct > s_astats.cpu_peak_pct) s_astats.cpu_peak_pct = pct;
}

/* ============================================================================
 * 3. Display Sink Bridge (RGB565 -> RGBA8888 for HTML Canvas)
 * ============================================================================ */
static uint8_t  *s_rgba_fb = NULL;
static uint16_t  s_rgba_w = 0, s_rgba_h = 0;

static void wasm_flush_rect(void *ctx, int x, int y, int w, int h, const uint16_t *rgb565)
{
    (void)ctx;
    if (!rgb565 || w <= 0 || h <= 0) return;
    uint16_t fw = p4_display_width();
    uint16_t fh = p4_display_height();
    if (!s_rgba_fb || s_rgba_w != fw || s_rgba_h != fh) {
        free(s_rgba_fb);
        s_rgba_fb = (uint8_t *)calloc((size_t)fw * (size_t)fh * 4U, 1);
        s_rgba_w = fw;
        s_rgba_h = fh;
    }
    if (!s_rgba_fb) return;

    for (int row = 0; row < h; row++) {
        int dy = y + row;
        if (dy < 0 || dy >= fh) continue;
        const uint16_t *src = rgb565 + row * w;
        uint8_t *dst = s_rgba_fb + ((size_t)dy * fw + (size_t)x) * 4U;
        for (int col = 0; col < w; col++) {
            int dx = x + col;
            if (dx < 0 || dx >= fw) { dst += 4; continue; }
            uint16_t c = src[col];
            uint8_t r = (uint8_t)(((c >> 11) & 0x1F) * 255U / 31U);
            uint8_t g = (uint8_t)(((c >> 5)  & 0x3F) * 255U / 63U);
            uint8_t b = (uint8_t)(( c        & 0x1F) * 255U / 31U);
            dst[0] = r; dst[1] = g; dst[2] = b; dst[3] = 255;
            dst += 4;
        }
    }
}

/* Hook called by p4_display.c's p4_display_init_native() / p4_display_init() */
bool p4_display_probe_waveshare_7dsi(void)
{
    return true; /* Always expose native 1280x720 HD canvas in browser */
}

esp_err_t p4_display_attach_waveshare_7dsi(void)
{
    p4_display_sink_t sink = {
        .name = "wasm_canvas_hd",
        .width = p4_display_width(),
        .height = p4_display_height(),
        .is_physical = true,
        .ctx = NULL,
        .flush_rect = wasm_flush_rect,
    };
    return p4_display_register_sink(&sink);
}

esp_err_t p4_display_set_brightness(uint8_t pct) { (void)pct; return ESP_OK; }
uint8_t   p4_display_get_brightness(void) { return 100; }

EMSCRIPTEN_KEEPALIVE int p4_wasm_get_fb_width(void)  { return (int)p4_display_width(); }
EMSCRIPTEN_KEEPALIVE int p4_wasm_get_fb_height(void) { return (int)p4_display_height(); }
EMSCRIPTEN_KEEPALIVE uint8_t *p4_wasm_get_fb_rgba(void) { return s_rgba_fb; }

/* ============================================================================
 * 4. Touch Input Bridge (p4_touch.h) -> HTML Canvas Pointer Events
 * ============================================================================ */
static p4_touch_cb_t s_touch_cbs[P4_TOUCH_MAX_LISTENERS];
static void         *s_touch_ctxs[P4_TOUCH_MAX_LISTENERS];
static size_t        s_num_touch_cbs = 0;

esp_err_t p4_touch_init(const p4_touch_config_t *cfg) { (void)cfg; return ESP_OK; }
void p4_touch_set_calibration(const p4_touch_calibration_t *cal) { (void)cal; }
void p4_touch_set_gesture_config(const p4_touch_gesture_config_t *gcfg) { (void)gcfg; }
esp_err_t p4_touch_register_source(const p4_touch_source_desc_t *desc) { (void)desc; return ESP_OK; }
esp_err_t p4_touch_start_poller(void) { return ESP_OK; }
esp_err_t p4_touch_inject_raw(p4_touch_source_type_t src, const p4_touch_raw_point_t *pts, size_t count) { (void)src; (void)pts; (void)count; return ESP_OK; }
esp_err_t p4_touch_add_gesture_listener(p4_touch_gesture_cb_t cb, void *user_ctx) { (void)cb; (void)user_ctx; return ESP_OK; }
esp_err_t p4_touch_bind_gesture(const p4_touch_gesture_binding_t *binding) { (void)binding; return ESP_OK; }
esp_err_t p4_touch_bind_gestures(const p4_touch_gesture_binding_t *bindings, size_t count) { (void)bindings; (void)count; return ESP_OK; }
void p4_touch_clear_gesture_bindings(void) {}
bool p4_touch_poll_event(p4_touch_event_t *out_ev) { (void)out_ev; return false; }
bool p4_touch_poll_gesture(p4_touch_gesture_t *out_g) { (void)out_g; return false; }
bool p4_touch_is_pressed(uint8_t pointer_id, int16_t *out_x, int16_t *out_y) { (void)pointer_id; (void)out_x; (void)out_y; return false; }
uint8_t p4_touch_active_count(void) { return 0; }
size_t p4_touch_get_active_points(p4_touch_point_t *out_pts, size_t max_pts) { (void)out_pts; (void)max_pts; return 0; }

esp_err_t p4_touch_add_listener(p4_touch_cb_t cb, void *user_ctx)
{
    if (!cb || s_num_touch_cbs >= P4_TOUCH_MAX_LISTENERS) return ESP_ERR_NO_MEM;
    s_touch_cbs[s_num_touch_cbs] = cb;
    s_touch_ctxs[s_num_touch_cbs] = user_ctx;
    s_num_touch_cbs++;
    return ESP_OK;
}

esp_err_t p4_touch_inject_point(p4_touch_source_type_t src, uint8_t pointer_id,
                                int16_t x, int16_t y, float pressure, bool pressed)
{
    p4_touch_event_t ev = {
        .type = pressed ? P4_TOUCH_DOWN : P4_TOUCH_UP,
        .source = src, .pointer_id = pointer_id, .active_count = pressed ? 1 : 0,
        .x = x, .y = y, .start_x = x, .start_y = y, .pressure = pressure,
        .timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000LL),
    };
    for (size_t i = 0; i < s_num_touch_cbs; i++) s_touch_cbs[i](&ev, s_touch_ctxs[i]);
    return ESP_OK;
}

EMSCRIPTEN_KEEPALIVE
void p4_wasm_touch_event(int type, int x, int y)
{
    p4_touch_event_t ev = {
        .type = (p4_touch_event_type_t)type,
        .source = P4_TOUCH_SRC_WEBUI,
        .pointer_id = 0,
        .active_count = (type == P4_TOUCH_UP || type == P4_TOUCH_CANCEL) ? 0 : 1,
        .x = (int16_t)x,
        .y = (int16_t)y,
        .start_x = (int16_t)x,
        .start_y = (int16_t)y,
        .pressure = 1.0f,
        .timestamp_ms = (uint32_t)(esp_timer_get_time() / 1000LL),
    };
    for (size_t i = 0; i < s_num_touch_cbs; i++) {
        s_touch_cbs[i](&ev, s_touch_ctxs[i]);
    }
}

/* ============================================================================
 * 5. USB-MIDI Bridge (p4_usb_midi.h) -> Browser Web MIDI API
 * ============================================================================ */
static p4_usb_midi_config_t s_mcfg;
static p4_usb_midi_status_t s_mst;

esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config)
{
    if (config) s_mcfg = *config;
    return ESP_OK;
}

void p4_usb_midi_get_status(p4_usb_midi_status_t *out)
{
    if (out) *out = s_mst;
}

esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4]) { (void)pkt; s_mst.tx_packets++; return ESP_OK; }
esp_err_t p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel) { (void)ch; (void)note; (void)vel; s_mst.tx_packets++; return ESP_OK; }
esp_err_t p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel) { (void)ch; (void)note; (void)vel; s_mst.tx_packets++; return ESP_OK; }
esp_err_t p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t value) { (void)ch; (void)cc; (void)value; s_mst.tx_packets++; return ESP_OK; }
esp_err_t p4_usb_midi_send_realtime(uint8_t status_byte) { (void)status_byte; s_mst.tx_packets++; return ESP_OK; }
esp_err_t p4_usb_midi_send_sysex(const uint8_t *data, size_t len) { (void)data; (void)len; s_mst.tx_packets++; return ESP_OK; }

EMSCRIPTEN_KEEPALIVE
void p4_wasm_midi_set_device(int connected, int vid, int pid, const char *name)
{
    s_mst.connected = (connected != 0);
    s_mst.connected_count = connected ? 1 : 0;
    s_mst.vid = (uint16_t)vid;
    s_mst.pid = (uint16_t)pid;
    snprintf(s_mst.product_name, sizeof(s_mst.product_name), "%s", name ? name : "Web MIDI");
}

EMSCRIPTEN_KEEPALIVE
void p4_wasm_midi_rx(int status, int d1, int d2)
{
    uint8_t st = (uint8_t)status;
    uint8_t cmd = st & 0xF0U;
    uint8_t ch  = st & 0x0FU;
    p4_event_t ev = {0};
    ev.channel = ch;

    if (cmd == 0x90U && d2 > 0) {
        ev.type = P4_EVT_NOTE_ON;
        ev.id = (uint16_t)(d1 & 0x7F);
        ev.value = (float)(d2 & 0x7F) / 127.0f;
    } else if (cmd == 0x80U || (cmd == 0x90U && d2 == 0)) {
        ev.type = P4_EVT_NOTE_OFF;
        ev.id = (uint16_t)(d1 & 0x7F);
        ev.value = 0.0f;
    } else if (cmd == 0xB0U) {
        ev.type = P4_EVT_CC;
        ev.id = (uint16_t)(d1 & 0x7F);
        ev.value = (float)(d2 & 0x7F) / 127.0f;
    } else if (cmd == 0xE0U) {
        int bend = ((d2 & 0x7F) << 7) | (d1 & 0x7F);
        ev.type = P4_EVT_PITCH_BEND;
        ev.value = (float)(bend - 8192) / 8192.0f;
    } else {
        return;
    }

    s_mst.rx_packets++;
    uint8_t raw[4] = { (uint8_t)(cmd >> 4), st, (uint8_t)d1, (uint8_t)d2 };
    if (s_mcfg.event_cb) {
        s_mcfg.event_cb(&ev, raw, s_mcfg.user_ctx);
    }
    if (s_mcfg.forward_to_audio) {
        p4_audio_post_event(&ev);
    }
}

/* ============================================================================
 * 6. Controls Registry (p4_controls.h) + SDIO Link Stubs
 * ============================================================================ */
static p4_ctrl_desc_t     s_ctrls[P4_MAX_CONTROLS];
static float              s_ctrl_vals[P4_MAX_CONTROLS];
static uint8_t            s_ctrl_leds[P4_MAX_CONTROLS];
static size_t             s_num_ctrls = 0;
static p4_ctrl_change_cb_t s_ctrl_cb = NULL;
static void              *s_ctrl_cb_ctx = NULL;

esp_err_t p4_controls_init(const char *synth_name, const char *layout_mode)
{
    (void)synth_name; (void)layout_mode;
    s_num_ctrls = 0;
    memset(s_ctrl_vals, 0, sizeof(s_ctrl_vals));
    memset(s_ctrl_leds, 0, sizeof(s_ctrl_leds));
    return ESP_OK;
}

esp_err_t p4_ctrl_register(const p4_ctrl_desc_t *desc)
{
    if (!desc || s_num_ctrls >= P4_MAX_CONTROLS) return ESP_ERR_NO_MEM;
    s_ctrls[s_num_ctrls] = *desc;
    s_ctrl_vals[s_num_ctrls] = desc->def;
    s_num_ctrls++;
    return ESP_OK;
}

void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx) { s_ctrl_cb = cb; s_ctrl_cb_ctx = user_ctx; }
esp_err_t p4_controls_start_hw_scanner(void) { return ESP_OK; }

void p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src)
{
    if (value < 0.0f) value = 0.0f;
    if (value > 1.0f) value = 1.0f;
    for (size_t i = 0; i < s_num_ctrls; i++) {
        if (s_ctrls[i].id == id) {
            s_ctrl_vals[i] = value;
            break;
        }
    }
    if (s_ctrl_cb) s_ctrl_cb(id, value, src, s_ctrl_cb_ctx);
}

float p4_ctrl_get_value(uint16_t id)
{
    for (size_t i = 0; i < s_num_ctrls; i++) {
        if (s_ctrls[i].id == id) return s_ctrl_vals[i];
    }
    return 0.0f;
}

void p4_ctrl_set_led(uint16_t id, uint8_t level)
{
    for (size_t i = 0; i < s_num_ctrls; i++) {
        if (s_ctrls[i].id == id) { s_ctrl_leds[i] = level; return; }
    }
}

void p4_controls_handle_midi_cc(uint8_t cc, float norm_val)
{
    for (size_t i = 0; i < s_num_ctrls; i++) {
        if (s_ctrls[i].midi_cc == (int16_t)cc) {
            p4_ctrl_set_value(s_ctrls[i].id, norm_val, P4_CTRL_SRC_USB_MIDI);
        }
    }
}

size_t p4_controls_serialize_schema(char *out_buf, size_t out_size) { (void)out_buf; (void)out_size; return 0; }
size_t p4_controls_get_leds(uint8_t *out_buf, size_t max_len) { (void)out_buf; (void)max_len; return 0; }
bool p4_controls_leds_dirty(void) { return false; }
size_t p4_controls_serialize_leds(char *out_buf, size_t out_size) { (void)out_buf; (void)out_size; return 0; }

EMSCRIPTEN_KEEPALIVE
void p4_wasm_ctrl_set(int id, float value)
{
    p4_ctrl_set_value((uint16_t)id, value, P4_CTRL_SRC_WEBUI);
}

esp_err_t p4_sdio_link_start(void) { return ESP_OK; }
bool p4_sdio_link_is_online(void) { return true; }
bool p4_sdio_link_set_wifi(const char *ssid, const char *pass) { (void)ssid; (void)pass; return true; }
bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value) { (void)ctrl_id; (void)value; return true; }
void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx) { (void)cb; (void)ctx; }

/* ============================================================================
 * 7. Virtual microSD (MEMFS /sdcard) + Global Settings Overlay Stub
 * ============================================================================ */
esp_err_t p4_sd_init(void)
{
    mkdir(P4_SD_MOUNT_POINT, 0755);
    mkdir(P4_SD_MOUNT_POINT "/samples", 0755);
    mkdir(P4_SD_MOUNT_POINT "/drums", 0755);
    mkdir(P4_SD_MOUNT_POINT "/projects", 0755);
    mkdir(P4_SD_MOUNT_POINT "/recordings", 0755);
    return ESP_OK;
}

void p4_sd_get_status(p4_sd_status_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->mounted = true;
    out->total_mb = 64;
    out->free_mb = 60;
}

int p4_sd_scan_wav_dir(const char *dir_path, p4_wav_sample_t *out_arr, int max_out, size_t max_bytes_per_file)
{
    (void)dir_path; (void)out_arr; (void)max_out; (void)max_bytes_per_file;
    return 0;
}

esp_err_t p4_sd_save_blob(const char *rel_path, const void *data, size_t len) { (void)rel_path; (void)data; (void)len; return ESP_OK; }
esp_err_t p4_sd_load_blob(const char *rel_path, void *data, size_t max_len, size_t *out_len) { (void)rel_path; (void)data; (void)max_len; (void)out_len; return ESP_ERR_NOT_FOUND; }
esp_err_t p4_sd_tape_start(uint32_t sample_rate) { (void)sample_rate; return ESP_OK; }
esp_err_t p4_sd_tape_stop(void) { return ESP_OK; }
bool p4_sd_tape_is_recording(void) { return false; }
void p4_sd_tape_push(const float *left, const float *right, size_t num_frames) { (void)left; (void)right; (void)num_frames; }

static bool s_settings_open = false;
void p4_settings_init(void) { s_settings_open = false; }
void p4_settings_open(void) { s_settings_open = true; }
void p4_settings_close(void) { s_settings_open = false; }
bool p4_settings_is_open(void) { return s_settings_open; }

void p4_settings_draw_button(int x, int y, int w, int h, const p4_settings_theme_t *th)
{
    if (!th) return;
    p4_gfx_fill_rect(x, y, w, h, th->panel2);
    p4_gfx_rect(x, y, w, h, th->accent);
    p4_gfx_text(x + (w - 36) / 2, y + (h - 16) / 2, "SET", th->accent, th->panel2, 2);
}

void p4_settings_draw(const p4_settings_theme_t *th)
{
    if (!th) return;
    p4_gfx_clear(th->bg);
    p4_gfx_fill_rect(220, 140, 840, 440, th->panel);
    p4_gfx_rect(220, 140, 840, 440, th->accent);
    p4_gfx_text(260, 180, "P4-1 SYNTH WASM WEB PREVIEW", th->accent, th->panel, 3);
    p4_gfx_text(260, 250, "Running unmodified Layer 1 firmware in WebAssembly.", th->text, th->panel, 2);
    p4_gfx_text(260, 290, "Web Audio: 48 kHz Stereo | Web MIDI: Auto-Detect", th->accent2, th->panel, 2);
    p4_gfx_text(260, 330, "OTA / NVS / SDMMC are simulated in browser mode.", th->muted, th->panel, 2);
    p4_gfx_fill_rect(540, 470, 200, 64, th->accent);
    p4_gfx_text(600, 494, "CLOSE", th->text_on_accent, th->accent, 2);
}

bool p4_settings_handle_touch(const p4_touch_event_t *ev, const p4_settings_theme_t *th)
{
    (void)th;
    if (!s_settings_open) return false;
    if (ev && ev->type == P4_TOUCH_DOWN) {
        s_settings_open = false;
    }
    return true;
}

/* Entry point invoking the unmodified Layer 1 synth's app_main() */
extern void app_main(void);

int main(void)
{
    app_main();
    return 0;
}
