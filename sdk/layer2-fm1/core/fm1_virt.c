#include "p4synth_fm1/fm1_virt.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_partition.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_timer.h"

static const char *TAG = "p4synth_l2_fm1";

/* ============================================================================
 * Lock-Free Stereo Audio FIFO (FM-1 Core 0/Task -> Layer 1 Core 1 ES8311)
 * ============================================================================ */
#define AUDIO_FIFO_FRAMES 2048 /* Must be power of 2 (~46 ms max cushion; normally ~3 ms full) */
static DRAM_ATTR float s_fifo_l[AUDIO_FIFO_FRAMES];
static DRAM_ATTR float s_fifo_r[AUDIO_FIFO_FRAMES];
static atomic_uint_fast32_t s_fifo_w;
static atomic_uint_fast32_t s_fifo_r_idx;

static void IRAM_ATTR fm1_audio_core1_cb(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx)
{
    (void)user_ctx;

    /* Forward any Web UI key events arriving through Core 1 queue back into virtual keybed */
    (void)events;
    (void)num_events;

    uint32_t r = atomic_load_explicit(&s_fifo_r_idx, memory_order_relaxed);
    uint32_t w = atomic_load_explicit(&s_fifo_w, memory_order_acquire);
    uint32_t avail = w - r;

    size_t take = (avail < num_frames) ? (size_t)avail : num_frames;
    for (size_t i = 0; i < take; i++) {
        uint32_t idx = (r + i) & (AUDIO_FIFO_FRAMES - 1U);
        left[i]  = s_fifo_l[idx];
        right[i] = s_fifo_r[idx];
    }
    for (size_t i = take; i < num_frames; i++) {
        left[i]  = 0.0f;
        right[i] = 0.0f;
    }
    atomic_store_explicit(&s_fifo_r_idx, r + (uint32_t)take, memory_order_release);
}

void fm1_virt_audio_submit_q23(const int32_t *interleaved_lr, size_t num_frames)
{
    if (!interleaved_lr || num_frames == 0) return;
    /* FM-1 audio samples are signed 24-bit right-justified Q23 (-8388608..+8388607).
     * SLOOP 3 attenuates DAC output by ~12 dB for the tiny FM-1 speaker; apply +12 dB
     * makeup gain with tanhf soft-clipping for clean, full-scale ES8311 output. */
    const float inv_scale = 4.0f / 8388608.0f;
    uint32_t w = atomic_load_explicit(&s_fifo_w, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&s_fifo_r_idx, memory_order_acquire);
    uint32_t free_sp = AUDIO_FIFO_FRAMES - (w - r);
    size_t put = (num_frames < free_sp) ? num_frames : free_sp;

    for (size_t i = 0; i < put; i++) {
        uint32_t idx = (w + i) & (AUDIO_FIFO_FRAMES - 1U);
        s_fifo_l[idx] = p4_fast_tanhf((float)interleaved_lr[i * 2U] * inv_scale);
        s_fifo_r[idx] = p4_fast_tanhf((float)interleaved_lr[i * 2U + 1U] * inv_scale);
    }
    atomic_store_explicit(&s_fifo_w, w + (uint32_t)put, memory_order_release);
}

size_t fm1_virt_audio_free_frames(void)
{
    uint32_t w = atomic_load_explicit(&s_fifo_w, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&s_fifo_r_idx, memory_order_acquire);
    return (size_t)(AUDIO_FIFO_FRAMES - (w - r));
}

/* ============================================================================
 * Virtual FM-1 Panel State (Driven by Layer 1 p4_controls + USB-MIDI)
 * ============================================================================ */
static volatile uint32_t s_btn_mask = 0;
static volatile uint32_t s_key_mask = 0;
static uint32_t s_btn_seen = 0;
static uint32_t s_key_seen = 0;
static volatile int32_t s_enc_delta[FM1_VIRT_NUM_ENCODERS];

/* 4-byte USB-MIDI RX ring (Akai MPK Mini Mk4 -> FM-1 usb_midi_take) */
#define MIDI_RX_Q_SIZE 256
static uint8_t s_midi_q[MIDI_RX_Q_SIZE][4];
static atomic_uint_fast32_t s_midi_w;
static atomic_uint_fast32_t s_midi_r;

static void push_usb_midi_pkt(const uint8_t pkt[4])
{
    uint32_t w = atomic_load_explicit(&s_midi_w, memory_order_relaxed);
    uint32_t next = (w + 1U) & (MIDI_RX_Q_SIZE - 1U);
    if (next == atomic_load_explicit(&s_midi_r, memory_order_acquire)) return;
    memcpy(s_midi_q[w], pkt, 4);
    atomic_store_explicit(&s_midi_w, next, memory_order_release);
}

bool fm1_virt_usb_midi_take(uint8_t pkt[4])
{
    uint32_t r = atomic_load_explicit(&s_midi_r, memory_order_relaxed);
    if (r == atomic_load_explicit(&s_midi_w, memory_order_acquire)) return false;
    memcpy(pkt, s_midi_q[r], 4);
    atomic_store_explicit(&s_midi_r, (r + 1U) & (MIDI_RX_Q_SIZE - 1U), memory_order_release);
    return true;
}

bool fm1_virt_usb_midi_connected(void)
{
    p4_usb_midi_status_t st;
    p4_usb_midi_get_status(&st);
    return st.connected;
}

static void on_l1_ctrl_changed(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    if (id >= FM1_CTRL_BTN_BASE && id < FM1_CTRL_BTN_BASE + FM1_VIRT_NUM_BUTTONS) {
        uint32_t bit = 1U << (id - FM1_CTRL_BTN_BASE);
        if (value > 0.5f) s_btn_mask |= bit;
        else              s_btn_mask &= ~bit;
    } else if (id >= FM1_CTRL_ENC_BASE && id < FM1_CTRL_ENC_BASE + FM1_VIRT_NUM_ENCODERS) {
        s_enc_delta[id - FM1_CTRL_ENC_BASE] += (int32_t)value;
    }
}

static void on_l1_usb_midi(const p4_event_t *evt, const uint8_t raw[4], void *ctx)
{
    (void)ctx;
    push_usb_midi_pkt(raw);
    /* Also mirror F3..G5 (MIDI 53..79) to FM-1 virtual keybed if desired */
    if (evt->type == P4_EVT_NOTE_ON || evt->type == P4_EVT_NOTE_OFF) {
        if (evt->id >= 53 && evt->id <= 79) {
            uint32_t bit = 1U << (evt->id - 53);
            if (evt->type == P4_EVT_NOTE_ON && evt->value > 0.0f) s_key_mask |= bit;
            else s_key_mask &= ~bit;
        }
    }
}

static void on_webui_key(bool note_on, uint8_t channel, uint8_t note, float velocity, void *ctx)
{
    (void)ctx;
    uint8_t vel7 = (uint8_t)(velocity * 127.0f);
    if (note_on && vel7 == 0) vel7 = 100;
    uint8_t pkt[4] = {
        (uint8_t)(note_on ? 0x09 : 0x08),
        (uint8_t)((note_on ? 0x90 : 0x80) | (channel & 0x0F)),
        (uint8_t)(note & 0x7F),
        note_on ? vel7 : 0,
    };
    push_usb_midi_pkt(pkt);
    if (note >= 53 && note <= 79) {
        uint32_t bit = 1U << (note - 53);
        if (note_on) s_key_mask |= bit;
        else         s_key_mask &= ~bit;
    }
}

uint32_t fm1_virt_buttons(void) { return s_btn_mask; }
uint32_t fm1_virt_keys(void)    { return s_key_mask; }

uint32_t fm1_virt_button_edges(uint32_t *released)
{
    uint32_t cur = s_btn_mask;
    uint32_t p = cur & ~s_btn_seen;
    if (released) *released = s_btn_seen & ~cur;
    s_btn_seen = cur;
    return p;
}

uint32_t fm1_virt_key_edges(uint32_t *released)
{
    uint32_t cur = s_key_mask;
    uint32_t p = cur & ~s_key_seen;
    if (released) *released = s_key_seen & ~cur;
    s_key_seen = cur;
    return p;
}

int fm1_virt_enc_take(int enc_idx)
{
    if (enc_idx < 0 || enc_idx >= FM1_VIRT_NUM_ENCODERS) return 0;
    int v = (int)s_enc_delta[enc_idx];
    s_enc_delta[enc_idx] = 0;
    return v;
}

void fm1_virt_led_set(int id, uint8_t level)
{
    if (id >= 0 && id < FM1_VIRT_NUM_BUTTONS) {
        p4_ctrl_set_led((uint16_t)(FM1_CTRL_BTN_BASE + id), level);
    }
}

/* ============================================================================
 * Virtual 240x240 RGB565 Display (Mirrored to Layer 1 p4_display -> Web UI)
 * ============================================================================ */
static int64_t s_last_flush_us = 0;

void fm1_virt_lcd_flush(void)
{
    s_last_flush_us = esp_timer_get_time();
    p4_display_present();
}

void fm1_virt_lcd_fill(int x, int y, int w, int h, uint16_t rgb565)
{
    p4_gfx_fill_rect(x, y, w, h, rgb565);
    int64_t now = esp_timer_get_time();
    if (now - s_last_flush_us >= 33000) {
        fm1_virt_lcd_flush();
    }
}

void fm1_virt_lcd_blit_be(int x, int y, int w, int h, const uint8_t *rgb565_be)
{
    if (!rgb565_be || w <= 0 || h <= 0) return;
    static uint16_t row_buf[FM1_VIRT_LCD_WIDTH];
    int cw = w > FM1_VIRT_LCD_WIDTH ? FM1_VIRT_LCD_WIDTH : w;
    for (int row = 0; row < h; row++) {
        const uint8_t *src = rgb565_be + (size_t)row * (size_t)w * 2U;
        for (int col = 0; col < cw; col++) {
            row_buf[col] = (uint16_t)(((uint16_t)src[col * 2] << 8) | src[col * 2 + 1]);
        }
        p4_display_blit_rect(x, y + row, cw, 1, row_buf);
    }
    int64_t now = esp_timer_get_time();
    if ((y + h >= FM1_VIRT_LCD_HEIGHT && x + cw >= FM1_VIRT_LCD_WIDTH) ||
        (now - s_last_flush_us >= 33000)) {
        fm1_virt_lcd_flush();
    }
}

/* ============================================================================
 * Virtual 1 MB NOR Flash (Persistent 'fm1_stor' SPI Flash + PSRAM XIP Mirror)
 * Debounced async dirty-sector writeback (500 ms coalescing, memcmp-before-erase)
 * eliminates synchronous SPI flash XIP stalls and reduces flash wear by ~100x.
 * ============================================================================ */
#define FM1_FLASH_SECTOR_SIZE  4096U
#define FM1_FLASH_NUM_SECTORS  (FM1_VIRT_FLASH_SIZE / FM1_FLASH_SECTOR_SIZE) /* 256 */
#define FM1_FLASH_WB_DEBOUNCE_US 500000LL

static uint8_t *s_flash = NULL;
static const esp_partition_t *s_flash_part = NULL;
static atomic_uint_fast32_t s_dirty_bitmap[FM1_FLASH_NUM_SECTORS / 32U];
static atomic_int_fast64_t  s_last_write_us = 0;
static bool s_wb_task_started = false;

static inline void mark_sector_dirty(uint32_t sector)
{
    if (sector >= FM1_FLASH_NUM_SECTORS) return;
    atomic_fetch_or_explicit(&s_dirty_bitmap[sector >> 5], 1U << (sector & 31U), memory_order_release);
    atomic_store_explicit(&s_last_write_us, esp_timer_get_time(), memory_order_release);
}

static void fm1_flash_wb_task(void *arg)
{
    (void)arg;
    uint8_t *verify_buf = (uint8_t *)heap_caps_malloc(FM1_FLASH_SECTOR_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!verify_buf) verify_buf = (uint8_t *)malloc(FM1_FLASH_SECTOR_SIZE);
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(150));
        if (!s_flash || !s_flash_part) continue;
        int64_t last_w = atomic_load_explicit(&s_last_write_us, memory_order_acquire);
        if (last_w == 0 || (esp_timer_get_time() - last_w) < FM1_FLASH_WB_DEBOUNCE_US) continue;

        for (uint32_t w = 0; w < FM1_FLASH_NUM_SECTORS / 32U; w++) {
            uint32_t mask = atomic_exchange_explicit(&s_dirty_bitmap[w], 0U, memory_order_acq_rel);
            while (mask) {
                uint32_t bit = (uint32_t)__builtin_ctz(mask);
                mask &= (mask - 1U);
                uint32_t sec = (w << 5) | bit;
                uint32_t off = sec * FM1_FLASH_SECTOR_SIZE;
                if (off + FM1_FLASH_SECTOR_SIZE > s_flash_part->size) continue;

                /* Skip erase+write if SPI flash sector already matches PSRAM mirror */
                if (verify_buf &&
                    esp_partition_read(s_flash_part, off, verify_buf, FM1_FLASH_SECTOR_SIZE) == ESP_OK &&
                    memcmp(verify_buf, s_flash + off, FM1_FLASH_SECTOR_SIZE) == 0) {
                    continue;
                }
                if (esp_partition_erase_range(s_flash_part, off, FM1_FLASH_SECTOR_SIZE) == ESP_OK) {
                    esp_partition_write(s_flash_part, off, s_flash + off, FM1_FLASH_SECTOR_SIZE);
                }
                vTaskDelay(pdMS_TO_TICKS(2));
            }
        }
    }
}

uint8_t *fm1_virt_flash_base(void) { return s_flash; }

int fm1_virt_flash_read(uint32_t addr, void *dst, uint32_t len)
{
    if (!s_flash || addr > FM1_VIRT_FLASH_SIZE || len > FM1_VIRT_FLASH_SIZE - addr) return -1;
    memcpy(dst, s_flash + addr, len);
    return 0;
}

int fm1_virt_flash_erase_sector(uint32_t addr)
{
    if (!s_flash || (addr & 4095U) || addr >= FM1_VIRT_FLASH_SIZE) return -1;
    memset(s_flash + addr, 0xFF, 4096);
    mark_sector_dirty(addr >> 12);
    return 0;
}

int fm1_virt_flash_program(uint32_t addr, const void *src, uint32_t len)
{
    if (!s_flash || addr > FM1_VIRT_FLASH_SIZE || len > FM1_VIRT_FLASH_SIZE - addr) return -1;
    const uint8_t *p = (const uint8_t *)src;
    for (uint32_t i = 0; i < len; i++) {
        s_flash[addr + i] &= p[i];
    }
    if (len > 0) {
        uint32_t s0 = addr >> 12;
        uint32_t s1 = (addr + len - 1U) >> 12;
        for (uint32_t s = s0; s <= s1; s++) mark_sector_dirty(s);
    }
    return 0;
}

/* ============================================================================
 * Registration of Canonical FM-1 Controls via Layer 1 SDK
 * ============================================================================ */
static void register_fm1_controls(const char *app_name)
{
    p4_controls_init(app_name ? app_name : "FM-1 Synth (Layer 2)", "layer2_fm1");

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
            .midi_cc = -1,
            .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }

    for (int i = 0; i < FM1_VIRT_NUM_BUTTONS; i++) {
        p4_ctrl_desc_t d = {
            .id = (uint16_t)(FM1_CTRL_BTN_BASE + i),
            .type = P4_CTRL_BUTTON,
            .group = (i >= 10) ? "FM-1 Transport" : "FM-1 Buttons",
            .label = btn_labels[i],
            .midi_cc = -1,
            .midi_note = -1,
        };
        p4_ctrl_register(&d);
    }

    p4_controls_set_callback(on_l1_ctrl_changed, NULL);
    p4_controls_start_hw_scanner();
}

esp_err_t fm1_virt_init(fm1_adapter_family_t family, const char *app_name)
{
    ESP_LOGI(TAG, "Initializing Layer 2 FM-1 Virtual Hardware Core (app='%s', adapter=%d)",
             app_name ? app_name : "FM-1", (int)family);

    atomic_init(&s_fifo_w, 0);
    atomic_init(&s_fifo_r_idx, 0);
    atomic_init(&s_midi_w, 0);
    atomic_init(&s_midi_r, 0);

    if (!s_flash) {
        s_flash = (uint8_t *)heap_caps_malloc(FM1_VIRT_FLASH_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_flash) return ESP_ERR_NO_MEM;
        s_flash_part = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, "fm1_stor");
        if (s_flash_part && s_flash_part->size >= FM1_VIRT_FLASH_SIZE) {
            esp_partition_read(s_flash_part, 0, s_flash, FM1_VIRT_FLASH_SIZE);
            ESP_LOGI(TAG, "Loaded persistent 1 MB FM-1 flash partition 'fm1_stor' into PSRAM XIP mirror");
        } else {
            memset(s_flash, 0xFF, FM1_VIRT_FLASH_SIZE);
        }
        if (!s_wb_task_started && s_flash_part) {
            s_wb_task_started = true;
            xTaskCreatePinnedToCore(fm1_flash_wb_task, "fm1_flash_wb", 3072, NULL, 2, NULL, 0);
        }
    }

    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    cfg.sample_rate = FM1_VIRT_SAMPLE_RATE;
    cfg.block_frames = 64;
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    ESP_ERROR_CHECK(p4_display_init(FM1_VIRT_LCD_WIDTH, FM1_VIRT_LCD_HEIGHT));
    register_fm1_controls(app_name);

    p4_audio_config_t acfg = {
        .sample_rate = FM1_VIRT_SAMPLE_RATE,
        .block_frames = 64,
        .volume_pct = 95,
        .enable_speaker_pa = true, /* NS4150B speaker active when 3.5mm headset is unplugged */
        .render_cb = fm1_audio_core1_cb,
        .user_ctx = NULL,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());

    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.forward_to_audio = false; /* Layer 2 feeds FM-1's own synth engine via usb_midi_take() */
    mcfg.event_cb = on_l1_usb_midi;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));

    p4_sdio_link_set_key_cb(on_webui_key, NULL);
    ESP_ERROR_CHECK(p4_sdio_link_start());
    return ESP_OK;
}
