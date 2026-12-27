/*
 * P4-1 Synth Layer 2 — Level 3 Universal WAMR Catch-All Host (vibe_wasm_p4.c)
 *
 * Runs ANY WebAssembly (.wasm) or WAMR AOT (.aot) firmware targeting the
 * Firmware Hub / VIBE WASM ABI on ESP32-P4 (400 MHz RISC-V + 32 MB PSRAM):
 *   - 3 env imports:  vibe_host_log, vibe_host_request, vibe_host_store
 *   - Core exports:   vibe_wasm_init, vibe_wasm_io, vibe_wasm_audio,
 *                     vibe_wasm_draw (480x320 RGB565), vibe_wasm_event
 *   - Full VIBE/FM-1 panel controls registered in Layer 1 p4_controls (WebUI + HW)
 *   - Native 7" 1280x720 display (2x pixel-perfect 960x640 VIBE screen + touch rails)
 *   - Exact EV.MIDI (5), EV.BUTTON (3), EV.ENCODER (4), EV.TOUCH (16) event bridge
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>
#include <pthread.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_pthread.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "wasm_export.h"

#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_settings_ui.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_ota.h"
#include "p4synth_fm1/fm1_virt.h"

static const char *TAG = "p4_wasm_l3";

#ifndef P4_WASM_APP_NAME
#define P4_WASM_APP_NAME "P4-WASM"
#endif

/* VIBE WASM ABI constants (from play.thefirmwarehub.com panel.js / worklet.js) */
#define VIBE_FB_W           480
#define VIBE_FB_H           320

#define VIBE_EV_PAD         1
#define VIBE_EV_KEY         2
#define VIBE_EV_BUTTON      3
#define VIBE_EV_ENCODER     4
#define VIBE_EV_MIDI        5
#define VIBE_EV_TOUCH       16

#define VIBE_BTN_F1         0
#define VIBE_BTN_F2         1
#define VIBE_BTN_F3         2
#define VIBE_BTN_F4         3
#define VIBE_BTN_F5         4
#define VIBE_BTN_F6         5
#define VIBE_BTN_SHIFT      6
#define VIBE_BTN_OCT_DOWN   7
#define VIBE_BTN_OCT_UP     8
#define VIBE_BTN_ENTER      9
#define VIBE_BTN_RETURN     16
#define VIBE_BTN_HOME       17
#define VIBE_BTN_LEFT       18
#define VIBE_BTN_MENU       19
#define VIBE_BTN_RIGHT      20
#define VIBE_BTN_REC        21
#define VIBE_BTN_STOP       22
#define VIBE_BTN_PLAY       23
#define VIBE_BTN_DATA_PUSH  24

#define VIBE_ENC_E1         0
#define VIBE_ENC_E2         1
#define VIBE_ENC_E3         2
#define VIBE_ENC_E4         3
#define VIBE_ENC_A          4
#define VIBE_ENC_B          5
#define VIBE_ENC_DATA       6

/* Extra WebUI VIBE control IDs beyond FM1_CTRL_BTN_BASE (200..213) / ENC (220..226) */
#define VIBE_CTRL_EXTRA_BASE 240 /* F1..F6, RETURN, STOP, LEFT, RIGHT, DATA */

extern const uint8_t p4_wasm_module_start[] asm("_binary_module_wasm_start");
extern const uint8_t p4_wasm_module_end[]   asm("_binary_module_wasm_end");

/* Lock-free stereo float32 ring buffer (WASM engine task -> Core 1 I2S callback) */
#define WASM_RING_FRAMES 2048u
#define WASM_RING_MASK   (WASM_RING_FRAMES - 1u)
static EXT_RAM_BSS_ATTR float s_buf_l[WASM_RING_FRAMES];
static EXT_RAM_BSS_ATTR float s_buf_r[WASM_RING_FRAMES];
static atomic_uint_fast32_t s_ring_w = 0;
static atomic_uint_fast32_t s_ring_r = 0;

/* Lock-free event queue (USB-MIDI / WebUI / HW Controls / Touch -> WASM engine thread) */
#define WASM_EV_Q 128u
typedef struct {
    int32_t  type;
    int32_t  id;
    int32_t  down;
    float    val;
    uint32_t midi;
} wasm_evt_t;
static wasm_evt_t s_ev_q[WASM_EV_Q];
static atomic_uint_fast32_t s_ev_w = 0;
static atomic_uint_fast32_t s_ev_r = 0;

static p4_settings_theme_t s_th;
static bool s_chrome_dirty = true;
static bool s_wide_ui = false; /* true on 1280x720 7" panel */

/* Touch drag state for 7" VIBE screen */
static int s_touch_mode = 0; /* 0=none, 1=softkey, 2=knob, 3=raw_touch, 4=rail_btn */
static int s_touch_id = -1;
static int s_touch_last_y = 0;

/* 7" Side rail buttons (left x=14..146, right x=1134..1266) */
typedef struct {
    int x, y, w, h;
    const char *label;
    int vibe_btn;
} rail_btn_t;

static const rail_btn_t s_rail_btns[] = {
    /* Left rail */
    {   14,  76, 132, 74, "HOME",  VIBE_BTN_HOME     },
    {   14, 166, 132, 74, "RET",   VIBE_BTN_RETURN   },
    {   14, 256, 132, 74, "SHIFT", VIBE_BTN_SHIFT    },
    {   14, 346, 132, 74, "MENU",  VIBE_BTN_MENU     },
    {   14, 456, 132, 74, "OCT-",  VIBE_BTN_OCT_DOWN },
    {   14, 546, 132, 74, "OCT+",  VIBE_BTN_OCT_UP   },
    /* Right rail */
    { 1134,  76, 132, 74, "PLAY",  VIBE_BTN_PLAY     },
    { 1134, 166, 132, 74, "STOP",  VIBE_BTN_STOP     },
    { 1134, 256, 132, 74, "REC",   VIBE_BTN_REC      },
    { 1134, 346, 132, 74, "ENTER", VIBE_BTN_ENTER    },
    { 1134, 456, 132, 74, "LEFT",  VIBE_BTN_LEFT     },
    { 1134, 546, 132, 74, "RIGHT", VIBE_BTN_RIGHT    },
};
#define NUM_RAIL_BTNS ((int)(sizeof(s_rail_btns) / sizeof(s_rail_btns[0])))

static inline void push_vibe_ev(int32_t type, int32_t id, int32_t down, float val, uint32_t midi)
{
    uint32_t w = atomic_load_explicit(&s_ev_w, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&s_ev_r, memory_order_acquire);
    if (w - r < WASM_EV_Q) {
        s_ev_q[w & (WASM_EV_Q - 1u)] = (wasm_evt_t){ type, id, down, val, midi };
        atomic_store_explicit(&s_ev_w, w + 1u, memory_order_release);
    }
}

/* PSRAM-backed WAMR allocator so multi-MB WASM linear memory never exhausts internal DRAM */
static void *psram_malloc(unsigned int size)
{
    void *p = heap_caps_malloc(size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : malloc(size);
}
static void *psram_realloc(void *ptr, unsigned int size)
{
    void *p = heap_caps_realloc(ptr, size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    return p ? p : realloc(ptr, size);
}
static void psram_free(void *ptr) { free(ptr); }

/* ---- 3 Universal VIBE/Firmware-Hub Host Imports ---- */
static void host_log_cb(wasm_exec_env_t env, int32_t ptr, int32_t len)
{
    wasm_module_inst_t inst = wasm_runtime_get_module_inst(env);
    if (!inst || len <= 0 || len > 256) return;
    if (!wasm_runtime_validate_app_addr(inst, (uint64_t)(uint32_t)ptr, (uint64_t)(uint32_t)len)) return;
    const char *s = (const char *)wasm_runtime_addr_app_to_native(inst, (uint64_t)(uint32_t)ptr);
    ESP_LOGI(TAG, "[wasm] %.*s", (int)len, s);
}

static void host_request_cb(wasm_exec_env_t env, int32_t what)
{
    (void)env; (void)what;
}

static int32_t host_store_cb(wasm_exec_env_t env, int32_t op,
                             int32_t np, int32_t nl, int32_t dp, int32_t len)
{
    (void)env; (void)op; (void)np; (void)nl; (void)dp; (void)len;
    return -1;
}

static NativeSymbol s_native_syms[] = {
    { "vibe_host_log",     (void *)host_log_cb,     "(ii)",    NULL },
    { "vibe_host_request", (void *)host_request_cb, "(i)",     NULL },
    { "vibe_host_store",   (void *)host_store_cb,   "(iiiii)i", NULL },
};

/* Core 1 real-time I2S render callback: drains stereo float32 ring lock-free */
static void IRAM_ATTR wasm_audio_cb(float *left, float *right, size_t num_frames,
                                    const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx; (void)events; (void)num_events;
    uint32_t r = atomic_load_explicit(&s_ring_r, memory_order_relaxed);
    uint32_t w = atomic_load_explicit(&s_ring_w, memory_order_acquire);
    uint32_t avail = w - r;
    for (size_t i = 0; i < num_frames; i++) {
        if (i < avail) {
            uint32_t idx = (r + (uint32_t)i) & WASM_RING_MASK;
            left[i]  = s_buf_l[idx];
            right[i] = s_buf_r[idx];
        } else {
            left[i] = 0.0f;
            right[i] = 0.0f;
        }
    }
    uint32_t take = (avail < (uint32_t)num_frames) ? avail : (uint32_t)num_frames;
    atomic_store_explicit(&s_ring_r, r + take, memory_order_release);
}

/* ---- USB-MIDI & WebUI Keyboard -> VIBE EV.MIDI (5) ---- */
static void on_usb_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)ev; (void)ctx;
    if (!raw || raw[1] < 0x80) return;
    uint32_t packed = (uint32_t)raw[1] | ((uint32_t)raw[2] << 8) | ((uint32_t)raw[3] << 16);
    push_vibe_ev(VIBE_EV_MIDI, 0, 0, 0.0f, packed);
}

static void on_webui_key(bool note_on, uint8_t channel, uint8_t note, float velocity, void *ctx)
{
    (void)ctx;
    uint8_t vel7 = (uint8_t)(velocity * 127.0f);
    if (note_on && vel7 == 0) vel7 = 100;
    uint8_t st = (uint8_t)((note_on ? 0x90 : 0x80) | (channel & 0x0F));
    uint32_t packed = (uint32_t)st | ((uint32_t)(note & 0x7F) << 8) | ((uint32_t)(note_on ? vel7 : 0) << 16);
    push_vibe_ev(VIBE_EV_MIDI, 0, 0, 0.0f, packed);
}

/* ---- Canonical FM-1 / VIBE Controls (WebUI + Hardware Encoders) -> VIBE Events ---- */
static const int s_fm1_btn_to_vibe[FM1_VIRT_NUM_BUTTONS] = {
    VIBE_BTN_OCT_DOWN, /* 0: OCT- */
    VIBE_BTN_OCT_UP,   /* 1: OCT+ */
    VIBE_BTN_F1,       /* 2: FX   */
    VIBE_BTN_ENTER,    /* 3: SEL  */
    VIBE_BTN_F2,       /* 4: ENV  */
    VIBE_BTN_F3,       /* 5: LFO  */
    VIBE_BTN_F4,       /* 6: EDIT */
    VIBE_BTN_MENU,     /* 7: GLO  */
    VIBE_BTN_HOME,     /* 8: HOME */
    VIBE_BTN_SHIFT,    /* 9: SAVE */
    VIBE_BTN_F5,       /* 10: ARP */
    VIBE_BTN_F6,       /* 11: SEQ */
    VIBE_BTN_PLAY,     /* 12: PLAY */
    VIBE_BTN_REC,      /* 13: REC  */
};

static const int s_fm1_enc_to_vibe[FM1_VIRT_NUM_ENCODERS] = {
    VIBE_ENC_DATA, /* 0: SELECT  */
    VIBE_ENC_A,    /* 1: ALGO    */
    VIBE_ENC_E1,   /* 2: KNOB 1  */
    VIBE_ENC_E2,   /* 3: KNOB 2  */
    VIBE_ENC_E3,   /* 4: KNOB 3  */
    VIBE_ENC_E4,   /* 5: KNOB 4  */
    VIBE_ENC_B,    /* 6: PRESETS */
};

static const int s_extra_btn_to_vibe[] = {
    VIBE_BTN_F1, VIBE_BTN_F2, VIBE_BTN_F3, VIBE_BTN_F4, VIBE_BTN_F5, VIBE_BTN_F6,
    VIBE_BTN_RETURN, VIBE_BTN_STOP, VIBE_BTN_LEFT, VIBE_BTN_RIGHT, VIBE_BTN_DATA_PUSH,
};
static const char *s_extra_btn_labels[] = {
    "F1", "F2", "F3", "F4", "F5", "F6",
    "RET", "STOP", "LEFT", "RIGHT", "DATA",
};
#define NUM_EXTRA_BTNS ((int)(sizeof(s_extra_btn_to_vibe) / sizeof(s_extra_btn_to_vibe[0])))

static void on_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    if (id >= FM1_CTRL_BTN_BASE && id < FM1_CTRL_BTN_BASE + FM1_VIRT_NUM_BUTTONS) {
        int vb = s_fm1_btn_to_vibe[id - FM1_CTRL_BTN_BASE];
        push_vibe_ev(VIBE_EV_BUTTON, vb, value > 0.5f ? 1 : 0, 0.0f, 0);
    } else if (id >= FM1_CTRL_ENC_BASE && id < FM1_CTRL_ENC_BASE + FM1_VIRT_NUM_ENCODERS) {
        int ve = s_fm1_enc_to_vibe[id - FM1_CTRL_ENC_BASE];
        if (value != 0.0f) push_vibe_ev(VIBE_EV_ENCODER, ve, 0, value, 0);
    } else if (id >= VIBE_CTRL_EXTRA_BASE && id < VIBE_CTRL_EXTRA_BASE + NUM_EXTRA_BTNS) {
        int vb = s_extra_btn_to_vibe[id - VIBE_CTRL_EXTRA_BASE];
        push_vibe_ev(VIBE_EV_BUTTON, vb, value > 0.5f ? 1 : 0, 0.0f, 0);
    }
}

static void register_vibe_controls(void)
{
    p4_controls_init(P4_WASM_APP_NAME, "layer2_fm1");

    static const char *btn_labels[FM1_VIRT_NUM_BUTTONS] = {
        "OCT-", "OCT+", "FX", "SEL", "ENV", "LFO", "EDIT",
        "GLO", "HOME", "SAVE", "ARP", "SEQ", "PLAY", "REC"
    };
    static const char *enc_labels[FM1_VIRT_NUM_ENCODERS] = {
        "SELECT", "ALGO", "KNOB 1", "KNOB 2", "KNOB 3", "KNOB 4", "PRESETS"
    };

    for (int i = 0; i < FM1_VIRT_NUM_ENCODERS; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(FM1_CTRL_ENC_BASE + i),
            .type = P4_CTRL_ENCODER,
            .group = "FM-1 Encoders",
            .label = enc_labels[i],
            .midi_cc = -1, .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    for (int i = 0; i < FM1_VIRT_NUM_BUTTONS; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(FM1_CTRL_BTN_BASE + i),
            .type = P4_CTRL_BUTTON,
            .group = (i >= 10) ? "FM-1 Transport" : "FM-1 Buttons",
            .label = btn_labels[i],
            .midi_cc = -1, .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }
    for (int i = 0; i < NUM_EXTRA_BTNS; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(VIBE_CTRL_EXTRA_BASE + i),
            .type = P4_CTRL_BUTTON,
            .group = (i < 6) ? "VIBE Softkeys" : "VIBE Nav",
            .label = s_extra_btn_labels[i],
            .midi_cc = -1, .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }

    p4_controls_set_callback(on_ctrl_changed, NULL);
    p4_controls_start_hw_scanner();
}

/* ---- 7" Touchscreen Handler (SET button, side rails, VIBE 480x320 touch/knobs/F1-F6) ---- */
static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;
    if (p4_settings_handle_touch(ev, &s_th)) {
        if (!p4_settings_is_open()) s_chrome_dirty = true;
        return;
    }

    int x = ev->x, y = ev->y;
    if (ev->type == P4_TOUCH_DOWN) {
        if (y <= 54 && x >= (int)p4_display_width() - 120) {
            p4_settings_open();
            return;
        }
        if (s_wide_ui) {
            for (int i = 0; i < NUM_RAIL_BTNS; i++) {
                const rail_btn_t *b = &s_rail_btns[i];
                if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h) {
                    s_touch_mode = 4;
                    s_touch_id = b->vibe_btn;
                    push_vibe_ev(VIBE_EV_BUTTON, b->vibe_btn, 1, 0.0f, 0);
                    return;
                }
            }
            /* Inside 2x scaled VIBE screen: x=160..1120, y=60..700 */
            if (x >= 160 && x < 1120 && y >= 60 && y < 700) {
                int vx = (x - 160) / 2;
                int vy = (y - 60) / 2;
                if (vy >= 282) {
                    int f = vx / 80;
                    if (f > 5) f = 5;
                    s_touch_mode = 1;
                    s_touch_id = VIBE_BTN_F1 + f;
                    push_vibe_ev(VIBE_EV_BUTTON, s_touch_id, 1, 0.0f, 0);
                } else if (vy >= 40 && vx >= 10 && vx < 470) {
                    int col = (vx - 10) / 115;
                    if (col > 3) col = 3;
                    s_touch_mode = 2;
                    s_touch_id = VIBE_ENC_E1 + col;
                    s_touch_last_y = vy;
                } else {
                    s_touch_mode = 3;
                    push_vibe_ev(VIBE_EV_TOUCH, 0, 1, (float)(vy * 512 + vx), 0);
                }
            }
        }
    } else if (ev->type == P4_TOUCH_MOVE) {
        if (s_wide_ui && s_touch_mode == 2) {
            int vy = (y - 60) / 2;
            int dy = s_touch_last_y - vy;
            if (dy >= 4 || dy <= -4) {
                int steps = dy / 4;
                s_touch_last_y -= steps * 4;
                push_vibe_ev(VIBE_EV_ENCODER, s_touch_id, 0, (float)steps, 0);
            }
        } else if (s_wide_ui && s_touch_mode == 3) {
            int vx = (x - 160) / 2; if (vx < 0) vx = 0; if (vx > 479) vx = 479;
            int vy = (y - 60) / 2;  if (vy < 0) vy = 0; if (vy > 319) vy = 319;
            push_vibe_ev(VIBE_EV_TOUCH, 1, 1, (float)(vy * 512 + vx), 0);
        }
    } else if (ev->type == P4_TOUCH_UP) {
        if (s_touch_mode == 1 || s_touch_mode == 4) {
            push_vibe_ev(VIBE_EV_BUTTON, s_touch_id, 0, 0.0f, 0);
        } else if (s_touch_mode == 3) {
            int vx = (x - 160) / 2; if (vx < 0) vx = 0; if (vx > 479) vx = 479;
            int vy = (y - 60) / 2;  if (vy < 0) vy = 0; if (vy > 319) vy = 319;
            push_vibe_ev(VIBE_EV_TOUCH, 2, 0, (float)(vy * 512 + vx), 0);
        }
        s_touch_mode = 0;
        s_touch_id = -1;
    }
}

/* ---- 7" Chrome & Fast 2x Pixel-Doubling Blit (480x320 -> 960x640 @ 160,60) ---- */
static void draw_chrome(void)
{
    if (!s_wide_ui) return;
    p4_gfx_clear(s_th.bg);
    p4_gfx_fill_rect(0, 0, 1280, 52, s_th.panel);
    p4_gfx_hline(0, 52, 1280, s_th.border);
    p4_gfx_text(18, 16, P4_WASM_APP_NAME, s_th.accent, s_th.panel, 3);
    p4_gfx_text(340, 20, "WAMR L3 RUNTIME", s_th.muted, s_th.panel, 2);
    p4_settings_draw_button(1168, 8, 98, 36, &s_th);

    /* Viewport frame around 960x640 VIBE screen */
    p4_gfx_rect(158, 58, 964, 644, s_th.border);

    /* Side rail buttons */
    for (int i = 0; i < NUM_RAIL_BTNS; i++) {
        const rail_btn_t *b = &s_rail_btns[i];
        p4_gfx_fill_round_rect(b->x, b->y, b->w, b->h, 8, s_th.panel);
        p4_gfx_round_rect(b->x, b->y, b->w, b->h, 8, s_th.border);
        int tw = (int)strlen(b->label) * 12;
        p4_gfx_text(b->x + (b->w - tw) / 2, b->y + (b->h - 14) / 2,
                    b->label, s_th.text, s_th.panel, 2);
    }
    s_chrome_dirty = false;
}

static void blit_vibe_fb(const uint16_t *src)
{
    uint16_t *dst = p4_display_fb();
    if (!dst || !src) return;

    if (s_wide_ui) {
        /* 2x pixel-perfect scale: 480x320 -> 960x640 at (160, 60) */
        static uint16_t row2x[960];
        for (int y = 0; y < VIBE_FB_H; y++) {
            const uint16_t *srow = src + y * VIBE_FB_W;
            uint32_t *d32 = (uint32_t *)row2x;
            for (int x = 0; x < VIBE_FB_W; x++) {
                uint32_t px = srow[x];
                d32[x] = px | (px << 16);
            }
            p4_display_blit_rect(160, 60 + y * 2,     960, 1, row2x);
            p4_display_blit_rect(160, 60 + y * 2 + 1, 960, 1, row2x);
        }
    } else {
        /* 240x240 virtual display fallback: 2x downsample 480x320 -> 240x160 centered */
        static uint16_t row1x[240];
        for (int y = 0; y < 160; y++) {
            const uint16_t *srow = src + (y * 2) * VIBE_FB_W;
            for (int x = 0; x < 240; x++) row1x[x] = srow[x * 2];
            p4_display_blit_rect(0, 40 + y, 240, 1, row1x);
        }
    }
}

static void show_fatal_error(const char *title, const char *detail)
{
    ESP_LOGE(TAG, "%s: %s", title, detail ? detail : "");
    draw_chrome();
    int x0 = s_wide_ui ? 220 : 8;
    int y0 = s_wide_ui ? 220 : 60;
    int sc = s_wide_ui ? 3 : 1;
    p4_gfx_fill_round_rect(x0 - 20, y0 - 20, s_wide_ui ? 840 : 224, s_wide_ui ? 220 : 100, 10, s_th.panel);
    p4_gfx_round_rect(x0 - 20, y0 - 20, s_wide_ui ? 840 : 224, s_wide_ui ? 220 : 100, 10, s_th.danger);
    p4_gfx_text(x0, y0, title, s_th.danger, s_th.panel, sc);
    if (detail) {
        char up[128];
        size_t n = strlen(detail);
        if (n >= sizeof(up)) n = sizeof(up) - 1;
        for (size_t i = 0; i < n; i++) {
            char c = detail[i];
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
            if (c < 32 || c > 95) c = ' ';
            up[i] = c;
        }
        up[n] = '\0';
        int max_c = s_wide_ui ? 62 : 34;
        for (int row = 0; row < 2 && (size_t)(row * max_c) < n; row++) {
            char line[66];
            size_t len = n - (size_t)(row * max_c);
            if ((int)len > max_c) len = (size_t)max_c;
            memcpy(line, up + row * max_c, len);
            line[len] = '\0';
            p4_gfx_text(x0, y0 + 48 + row * 24, line, s_th.text, s_th.panel, s_wide_ui ? 2 : 1);
        }
    }
    p4_gfx_text(x0, y0 + 110, "REVERTING TO WORKING SYNTH IN 4S...", s_th.accent2, s_th.panel, s_wide_ui ? 2 : 1);
    p4_display_flush(true);

    /* Wait 4 seconds (staying responsive to SET), then auto-rollback to working OTA slot */
    for (int i = 0; i < 80; i++) {
        if (p4_settings_is_open()) {
            while (p4_settings_is_open()) {
                p4_settings_draw(&s_th);
                p4_display_present();
                vTaskDelay(pdMS_TO_TICKS(50));
            }
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }
    p4_ota_rollback_now(title);
}

static void *wasm_engine_task(void *arg)
{
    (void)arg;
    RuntimeInitArgs init_args;
    memset(&init_args, 0, sizeof(init_args));
    init_args.mem_alloc_type = Alloc_With_Allocator;
    init_args.mem_alloc_option.allocator.malloc_func  = psram_malloc;
    init_args.mem_alloc_option.allocator.realloc_func = psram_realloc;
    init_args.mem_alloc_option.allocator.free_func    = psram_free;
    init_args.native_module_name = "env";
    init_args.native_symbols     = s_native_syms;
    init_args.n_native_symbols   = sizeof(s_native_syms) / sizeof(s_native_syms[0]);

    if (!wasm_runtime_full_init(&init_args)) {
        show_fatal_error("WAMR INIT FAILED", "CHECK PSRAM CONFIG");
        return NULL;
    }

    size_t mod_size = (size_t)(p4_wasm_module_end - p4_wasm_module_start);
    uint8_t *mod_copy = (uint8_t *)psram_malloc(mod_size);
    if (!mod_copy) {
        show_fatal_error("PSRAM OOM", "FAILED TO ALLOCATE MODULE BUFFER");
        return NULL;
    }
    memcpy(mod_copy, p4_wasm_module_start, mod_size);

    char err_buf[128] = {0};
    wasm_module_t module = wasm_runtime_load(mod_copy, (uint32_t)mod_size, err_buf, sizeof(err_buf));
    if (!module) {
        show_fatal_error("WASM LOAD FAILED", err_buf);
        return NULL;
    }

    wasm_module_inst_t inst = wasm_runtime_instantiate(module, 64 * 1024, 0, err_buf, sizeof(err_buf));
    if (!inst) {
        show_fatal_error("WASM INSTANTIATE FAILED", err_buf);
        return NULL;
    }
    wasm_exec_env_t exec_env = wasm_runtime_create_exec_env(inst, 64 * 1024);

    wasm_function_inst_t fn_init  = wasm_runtime_lookup_function(inst, "vibe_wasm_init");
    wasm_function_inst_t fn_io    = wasm_runtime_lookup_function(inst, "vibe_wasm_io");
    wasm_function_inst_t fn_audio = wasm_runtime_lookup_function(inst, "vibe_wasm_audio");
    wasm_function_inst_t fn_draw  = wasm_runtime_lookup_function(inst, "vibe_wasm_draw");
    wasm_function_inst_t fn_event = wasm_runtime_lookup_function(inst, "vibe_wasm_event");

    uint32_t argv[5] = {0};
    if (fn_init) {
        argv[0] = 48000u;
        wasm_runtime_call_wasm(exec_env, fn_init, 1, argv);
    }

    uint32_t io_off = 0;
    if (fn_io && wasm_runtime_call_wasm(exec_env, fn_io, 0, argv)) {
        io_off = argv[0];
    }
    ESP_LOGI(TAG, "WAMR Level 3 synth '%s' running! (mod=%u KB, io=0x%lx, fb=%ux%u)",
             P4_WASM_APP_NAME, (unsigned)(mod_size / 1024u), (unsigned long)io_off,
             p4_display_width(), p4_display_height());

    draw_chrome();
    p4_display_flush(true);

    int draw_div = 0;
    while (1) {
        /* 1. Drain MIDI / Button / Encoder / Touch events -> vibe_wasm_event */
        uint32_t er = atomic_load_explicit(&s_ev_r, memory_order_relaxed);
        uint32_t ew = atomic_load_explicit(&s_ev_w, memory_order_acquire);
        while (er != ew && fn_event) {
            wasm_evt_t e = s_ev_q[er & (WASM_EV_Q - 1u)];
            er++;
            union { float f; uint32_t u; } v = { e.val };
            argv[0] = (uint32_t)e.type;
            argv[1] = (uint32_t)e.id;
            argv[2] = (uint32_t)e.down;
            argv[3] = v.u;
            argv[4] = e.midi;
            wasm_runtime_call_wasm(exec_env, fn_event, 5, argv);
        }
        atomic_store_explicit(&s_ev_r, er, memory_order_release);

        /* 2. Render 128-frame stereo audio blocks when ring has room */
        uint32_t rw = atomic_load_explicit(&s_ring_w, memory_order_relaxed);
        uint32_t rr = atomic_load_explicit(&s_ring_r, memory_order_acquire);
        int blocks = 0;
        while (fn_audio && io_off && (WASM_RING_FRAMES - (rw - rr) >= 128u) && blocks < 4) {
            argv[0] = 128u;
            argv[1] = 0u;
            if (!wasm_runtime_call_wasm(exec_env, fn_audio, 2, argv)) break;
            const float *io = (const float *)wasm_runtime_addr_app_to_native(inst, io_off);
            if (!io) break;
            const float *ol = io + 256;
            const float *or_ = io + 512;
            for (uint32_t i = 0; i < 128u; i++) {
                uint32_t idx = (rw + i) & WASM_RING_MASK;
                s_buf_l[idx] = ol[i];
                s_buf_r[idx] = or_[i];
            }
            rw += 128u;
            atomic_store_explicit(&s_ring_w, rw, memory_order_release);
            blocks++;
        }

        /* 3. Draw 480x320 display frame (~20 FPS) or themed Global Settings overlay */
        if (++draw_div >= 10) {
            draw_div = 0;
            if (p4_settings_is_open()) {
                p4_settings_draw(&s_th);
                p4_display_present();
            } else {
                if (s_chrome_dirty) draw_chrome();
                if (fn_draw && wasm_runtime_call_wasm(exec_env, fn_draw, 0, argv)) {
                    uint32_t fb_off = argv[0];
                    if (fb_off && wasm_runtime_validate_app_addr(inst, fb_off, VIBE_FB_W * VIBE_FB_H * 2u)) {
                        const uint16_t *fb = (const uint16_t *)wasm_runtime_addr_app_to_native(inst, fb_off);
                        blit_vibe_fb(fb);
                        p4_display_present();
                    }
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(2));
    }
}

void app_main(void)
{
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    s_th = (p4_settings_theme_t){
        .synth_title = P4_WASM_APP_NAME,
        .bg = p4_rgb565(12, 16, 24), .panel = p4_rgb565(20, 28, 42), .panel2 = p4_rgb565(30, 42, 62),
        .border = p4_rgb565(64, 86, 118), .accent = p4_rgb565(56, 189, 248), .accent2 = p4_rgb565(251, 191, 36),
        .text = p4_rgb565(241, 245, 249), .text_on_accent = p4_rgb565(12, 16, 24),
        .muted = p4_rgb565(148, 163, 184), .danger = p4_rgb565(225, 52, 68), .on_panic = NULL,
    };

    ESP_ERROR_CHECK(p4_display_init_native(240, 240));
    s_wide_ui = (p4_display_width() >= 1200 && p4_display_height() >= 700);
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));

    register_vibe_controls();

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 95, .enable_speaker_pa = true, .render_cb = wasm_audio_cb,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.forward_to_audio = false;
    mcfg.event_cb = on_usb_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));

    p4_sdio_link_set_key_cb(on_webui_key, NULL);
    ESP_ERROR_CHECK(p4_sdio_link_start());

    /* Paint initial chrome + loading banner BEFORE WAMR loads so panel is never blank */
    draw_chrome();
    if (s_wide_ui) {
        p4_gfx_text(440, 350, "LOADING WASM SYNTH...", s_th.accent, s_th.bg, 3);
    } else {
        p4_gfx_clear(s_th.bg);
        p4_gfx_text(20, 110, "LOADING WASM...", s_th.accent, s_th.bg, 2);
    }
    p4_display_flush(true);

    /* WAMR calls pthread_self() internally, so the engine thread MUST be a pthread */
    esp_pthread_cfg_t pcfg = esp_pthread_get_default_config();
    pcfg.stack_size = 32768;
    pcfg.prio = 2;
    pcfg.pin_to_core = 0;
    pcfg.thread_name = "p4_wasm_l3";
    esp_pthread_set_cfg(&pcfg);
    pthread_t th;
    pthread_create(&th, NULL, wasm_engine_task, NULL);
    pthread_detach(th);
}
