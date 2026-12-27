/*
 * P4-1 Synth Layer 2 — Level 3 Universal WAMR Catch-All Host (vibe_wasm_p4.c)
 *
 * Runs ANY WebAssembly (.wasm) or WAMR AOT (.aot) firmware targeting the
 * Firmware Hub / VIBE WASM ABI on ESP32-P4 (400 MHz RISC-V + 32 MB PSRAM):
 *   - 3 env imports:  vibe_host_log, vibe_host_request, vibe_host_store
 *   - Core exports:   vibe_wasm_init, vibe_wasm_io, vibe_wasm_audio,
 *                     vibe_wasm_draw, vibe_wasm_event
 *
 * All WASM linear memory is allocated in 32 MB PSRAM so internal HP SRAM stays
 * wide open for I2S DMA, MIPI-DSI, USB-MIDI Host, and 4-bit SDIO!
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdatomic.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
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

static const char *TAG = "p4_wasm_l3";

#ifndef P4_WASM_APP_NAME
#define P4_WASM_APP_NAME "P4-WASM"
#endif

extern const uint8_t p4_wasm_module_start[] asm("_binary_module_wasm_start");
extern const uint8_t p4_wasm_module_end[]   asm("_binary_module_wasm_end");

/* Lock-free stereo float32 ring buffer (WASM engine task -> Core 1 I2S callback) */
#define WASM_RING_FRAMES 2048u
#define WASM_RING_MASK   (WASM_RING_FRAMES - 1u)
static EXT_RAM_BSS_ATTR float s_buf_l[WASM_RING_FRAMES];
static EXT_RAM_BSS_ATTR float s_buf_r[WASM_RING_FRAMES];
static atomic_uint_fast32_t s_ring_w = 0;
static atomic_uint_fast32_t s_ring_r = 0;

/* Pending MIDI events from USB-MIDI / WebUI -> WASM engine thread */
#define WASM_MIDI_Q 64u
typedef struct { uint8_t type; uint16_t id; float val; } wasm_evt_t;
static wasm_evt_t s_ev_q[WASM_MIDI_Q];
static atomic_uint_fast32_t s_ev_w = 0;
static atomic_uint_fast32_t s_ev_r = 0;

static p4_settings_theme_t s_th;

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
    return -1; /* Fresh volatile store; SD persistence can be wired per-op later */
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
    (void)ctx;
    for (size_t i = 0; i < num_events; i++) {
        uint32_t w = atomic_load_explicit(&s_ev_w, memory_order_relaxed);
        uint32_t r = atomic_load_explicit(&s_ev_r, memory_order_acquire);
        if (w - r < WASM_MIDI_Q) {
            s_ev_q[w & (WASM_MIDI_Q - 1u)] = (wasm_evt_t){
                .type = (uint8_t)events[i].type, .id = events[i].id, .val = events[i].value
            };
            atomic_store_explicit(&s_ev_w, w + 1u, memory_order_release);
        }
    }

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

static void on_touch(const p4_touch_event_t *ev, void *ctx)
{
    (void)ctx;
    if (!ev) return;
    if (p4_settings_handle_touch(ev, &s_th)) return;
    if (ev->type == P4_TOUCH_DOWN && ev->y <= 60 && ev->x >= (int)p4_display_width() - 120) {
        p4_settings_open();
    }
}

static void on_midi(const p4_event_t *ev, const uint8_t raw[4], void *ctx)
{
    (void)raw; (void)ctx;
    p4_audio_post_event(ev);
}

static void wasm_engine_task(void *arg)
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
        ESP_LOGE(TAG, "WAMR init failed!");
        vTaskDelete(NULL);
        return;
    }

    size_t mod_size = (size_t)(p4_wasm_module_end - p4_wasm_module_start);
    uint8_t *mod_copy = (uint8_t *)psram_malloc(mod_size);
    if (!mod_copy) {
        ESP_LOGE(TAG, "Failed to allocate %u bytes in PSRAM for WASM module", (unsigned)mod_size);
        vTaskDelete(NULL);
        return;
    }
    memcpy(mod_copy, p4_wasm_module_start, mod_size);

    char err_buf[128] = {0};
    wasm_module_t module = wasm_runtime_load(mod_copy, (uint32_t)mod_size, err_buf, sizeof(err_buf));
    if (!module) {
        ESP_LOGE(TAG, "wasm_runtime_load failed: %s", err_buf);
        vTaskDelete(NULL);
        return;
    }

    wasm_module_inst_t inst = wasm_runtime_instantiate(module, 64 * 1024, 512 * 1024, err_buf, sizeof(err_buf));
    if (!inst) {
        ESP_LOGE(TAG, "wasm_runtime_instantiate failed: %s", err_buf);
        vTaskDelete(NULL);
        return;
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
    ESP_LOGI(TAG, "WAMR Level 3 synth '%s' running! (mod=%u KB, io=0x%lx)",
             P4_WASM_APP_NAME, (unsigned)(mod_size / 1024u), (unsigned long)io_off);

    int draw_div = 0;
    while (1) {
        /* 1. Drain MIDI events -> vibe_wasm_event */
        uint32_t er = atomic_load_explicit(&s_ev_r, memory_order_relaxed);
        uint32_t ew = atomic_load_explicit(&s_ev_w, memory_order_acquire);
        while (er != ew && fn_event) {
            wasm_evt_t e = s_ev_q[er & (WASM_MIDI_Q - 1u)];
            er++;
            if (e.type == P4_EVT_NOTE_ON || e.type == P4_EVT_NOTE_OFF) {
                union { float f; uint32_t u; } v = { e.val };
                argv[0] = 0; /* MIDI note event type */
                argv[1] = e.id;
                argv[2] = (e.type == P4_EVT_NOTE_ON && e.val > 0.0f) ? 1u : 0u;
                argv[3] = v.u;
                argv[4] = e.id;
                wasm_runtime_call_wasm(exec_env, fn_event, 5, argv);
            }
        }
        atomic_store_explicit(&s_ev_r, er, memory_order_release);

        /* 2. Render 128-frame stereo audio blocks when ring has room */
        uint32_t rw = atomic_load_explicit(&s_ring_w, memory_order_relaxed);
        uint32_t rr = atomic_load_explicit(&s_ring_r, memory_order_acquire);
        if (fn_audio && io_off && (WASM_RING_FRAMES - (rw - rr) >= 128u)) {
            argv[0] = 128u;
            argv[1] = 0u;
            if (wasm_runtime_call_wasm(exec_env, fn_audio, 2, argv)) {
                const float *io = (const float *)wasm_runtime_addr_app_to_native(inst, io_off);
                if (io) {
                    const float *ol = io + 256;
                    const float *or_ = io + 512;
                    for (uint32_t i = 0; i < 128u; i++) {
                        uint32_t idx = (rw + i) & WASM_RING_MASK;
                        s_buf_l[idx] = ol[i];
                        s_buf_r[idx] = or_[i];
                    }
                    atomic_store_explicit(&s_ring_w, rw + 128u, memory_order_release);
                }
            }
        }

        /* 3. Draw display frame (~20 FPS) or themed Global Settings overlay */
        if (++draw_div >= 10) {
            draw_div = 0;
            if (p4_settings_is_open()) {
                p4_settings_draw(&s_th);
                p4_display_present();
            } else if (fn_draw && wasm_runtime_call_wasm(exec_env, fn_draw, 0, argv)) {
                uint32_t fb_off = argv[0];
                if (fb_off && wasm_runtime_validate_app_addr(inst, fb_off, 240u * 240u * 2u)) {
                    const uint16_t *fb = (const uint16_t *)wasm_runtime_addr_app_to_native(inst, fb_off);
                    p4_display_blit_rect(0, 0, 240, 240, fb);
                    p4_display_present();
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

    ESP_ERROR_CHECK(p4_display_init(240, 240));
    ESP_ERROR_CHECK(p4_touch_init(NULL));
    ESP_ERROR_CHECK(p4_touch_add_listener(on_touch, NULL));
    ESP_ERROR_CHECK(p4_controls_init(P4_WASM_APP_NAME, "layer2_wasm"));

    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate, .block_frames = cfg.block_frames,
        .volume_pct = 90, .enable_speaker_pa = true, .render_cb = wasm_audio_cb,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());
    p4_settings_init();

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));
    ESP_ERROR_CHECK(p4_sdio_link_start());

    xTaskCreatePinnedToCore(wasm_engine_task, "p4_wasm_l3", 16384, NULL, 5, NULL, 0);
}
