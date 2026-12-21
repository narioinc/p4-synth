/*
 * P4-1 Synth Layer 2 Adapter: sloop3-hal
 *
 * Implements the complete hal/fm1/ headers surface used by SLOOP 3 (isod89/sloop3-fm1)
 * and any HAL/PC-Twin style FM-1 firmware on top of Layer 2 fm1_virt + Layer 1 SDK,
 * allowing unmodified upstream firmware sources to compile and run natively on ESP32-P4.
 */

#include "p4synth_fm1/fm1_virt.h"

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"

/* Required by SLOOP 3 when compiled with -DHOST */
uint8_t *host_win = NULL;

/* ---- Time & System ---- */
static uint32_t s_lsb_mhz = 60;

void time_init(uint32_t mhz)
{
    s_lsb_mhz = mhz ? mhz : 60;
    if (!host_win && fm1_virt_flash_base()) {
        host_win = fm1_virt_flash_base() + 0x4000u;
    }
}
uint32_t time_ticks(void) { return (uint32_t)((uint64_t)esp_timer_get_time() * s_lsb_mhz); }
uint32_t time_mhz(void) { return s_lsb_mhz; }
void time_wait_us(uint32_t us)
{
    if (us >= 1000) vTaskDelay(pdMS_TO_TICKS(us / 1000));
    else esp_rom_delay_us(us);
}

void sys_download_mode(void) { }
void sys_supplies_stock(void) { }
uint32_t sys_reset_bits(void) { return 1u; }
void sys_wdt_arm(void) { }
void sys_wdt_feed(void) { vTaskDelay(0); }
void sys_wdt_stop(void) { }
uint32_t sys_p33_timeouts(void) { return 0; }

/* ---- Flash & XIP Window ---- */
int flash_open(void)
{
    if (!host_win && fm1_virt_flash_base()) {
        host_win = fm1_virt_flash_base() + 0x4000u;
    }
    return 0;
}
uint32_t flash_jedec(void) { return 0x00EF4014u; }
int flash_read(uint32_t a, void *dst, uint32_t n) { return fm1_virt_flash_read(a, dst, n); }
int flash_busy(void) { return 0; }
void flash_wait_idle(void) { }
int flash_erase_start(uint32_t a) { return fm1_virt_flash_erase_sector(a); }
int flash_program_start(uint32_t a, const void *src, uint32_t n) { return fm1_virt_flash_program(a, src, n); }
int flash_xip_on(void) { return 1; }
void flash_plain_from(uint32_t from) { (void)from; }
void flash_xip_forget(uint32_t off, uint32_t len) { (void)off; (void)len; }

/* ---- 240x240 RGB565 Display (Mirrored to Virtual Display @ p4-synth.local) ---- */
void lcd_init(void) { fm1_virt_lcd_fill(0, 0, 240, 240, 0); fm1_virt_lcd_flush(); }
void lcd_fill(int x, int y, int w, int h, uint16_t c) { fm1_virt_lcd_fill(x, y, w, h, c); }
void lcd_text(int col, int row, const char *s, uint16_t fg, uint16_t bg) { (void)col; (void)row; (void)s; (void)fg; (void)bg; }
void lcd_char(int x, int y, char c, uint16_t fg, uint16_t bg, int scale) { (void)x; (void)y; (void)c; (void)fg; (void)bg; (void)scale; }
void lcd_tile_start(int x, int y, int w, int h, const void *px)
{
    static bool s_logged_lcd = false;
    if (!s_logged_lcd) {
        s_logged_lcd = true;
        ESP_LOGI("sloop3_hal", "First LCD tile rendered (%d,%d %dx%d) -> Virtual Display", x, y, w, h);
    }
    fm1_virt_lcd_blit_be(x, y, w, h, (const uint8_t *)px);
}
int lcd_tile_busy(void) { return 0; }
void keys_init(void) { }
int key_down(uint32_t c) { (void)c; return 0; }

/* ---- FM-1 Front Panel (Backed by Layer 1 p4_controls + Web UI + USB-MIDI) ---- */
void panel_init(void) { }
int panel_step(void) { return 1; }
void panel_dark(void) { }
void panel_ticking(void) { }
void panel_tick(void) { }
void panel_glow_us(int us) { (void)us; }
uint32_t panel_keys(void) { return fm1_virt_keys(); }
uint32_t panel_buttons(void) { return fm1_virt_buttons(); }
uint32_t panel_key_edges(uint32_t *rel) { return fm1_virt_key_edges(rel); }
uint32_t panel_button_edges(uint32_t *rel) { return fm1_virt_button_edges(rel); }
int panel_enc_take(int e) { return fm1_virt_enc_take(e); }
void panel_led(int id, int on) { fm1_virt_led_set(id, on ? 255 : 0); }
void panel_glow(int id) { fm1_virt_led_set(id, 64); }
void panel_glow_clear(void) { for (int i = 0; i < 14; i++) fm1_virt_led_set(i, 0); }
void panel_level(int id, int lvl) { fm1_virt_led_set(id, (uint8_t)(lvl * 32)); }
void panel_glow_off(void) { }
int panel_map(const uint8_t btn[14], const uint8_t enc[7], const int8_t dir[7]) { (void)btn; (void)enc; (void)dir; return 0; }
uint32_t panel_raw_buttons(void) { return fm1_virt_buttons(); }
int panel_raw_enc_take(int e) { return fm1_virt_enc_take(e); }

/* ---- 44.1 kHz Stereo Audio Bridge -> Layer 1 Core 1 ES8311 ---- */
static int32_t *s_abuf = NULL;
static uint32_t s_ahalf = 0;
static int s_afill = 0;

int audio_start(int32_t *buf, uint32_t half_words)
{
    s_abuf = buf;
    s_ahalf = half_words;
    s_afill = 0;
    ESP_LOGI("sloop3_hal", "SLOOP 3 audio_start(half_words=%lu) -> Layer 1 Core 1 ES8311", (unsigned long)half_words);
    return 0; /* AUDIO_OK */
}
int audio_half_free(void)
{
    if (!s_abuf || s_ahalf == 0) return 0;
    return fm1_virt_audio_free_frames() >= (s_ahalf / 2u);
}
int32_t *audio_free_half(void)
{
    return s_abuf + (uint32_t)s_afill * s_ahalf;
}
int audio_playing_half(void) { return s_afill ^ 1; }
void audio_half_done(void)
{
    if (!s_abuf || s_ahalf == 0) return;
    fm1_virt_audio_submit_q23(s_abuf + (uint32_t)s_afill * s_ahalf, s_ahalf / 2u);
    s_afill ^= 1;
}
void audio_stop(void) { s_abuf = NULL; }
uint32_t audio_rate_milli(void) { return 44100000u; }

/* ---- Second Core Offload (ESP32-P4 @ 400 MHz executes inline with huge headroom) ---- */
typedef void (*cpu1_fn_t)(uint32_t);
static cpu1_fn_t s_c1_job = NULL;
static uint32_t s_c1_arg = 0;
static uint32_t s_c1_jobs = 0;

int cpu1_start(void) { return 0; }
int cpu1_running(void) { return 1; }
int cpu1_run(cpu1_fn_t fn, uint32_t arg) { s_c1_job = fn; s_c1_arg = arg; return 1; }
int cpu1_wait(uint32_t t)
{
    (void)t;
    if (s_c1_job) {
        cpu1_fn_t f = s_c1_job;
        s_c1_job = NULL;
        f(s_c1_arg);
        s_c1_jobs++;
    }
    return 0;
}
void cpu1_stop(void) { s_c1_job = NULL; }
void cpu0_traps_quiet(void) { }
uint32_t cpu1_jobs(void) { return s_c1_jobs; }
uint32_t cpu1_misreads(void) { return 0; }
uint32_t cpu1_core_id(void) { return 1; }

/* ---- IRQ & USB-MIDI & ADC ---- */
void irq_start(void (*fn)(void)) { (void)fn; }
uint32_t irq_ticks(void) { return (uint32_t)(esp_timer_get_time() / 500u); }
void irq_off(void) { }
void irq_on(void) { }

void usb_midi_open(void) { }
void usb_midi_poll(void) { }
int usb_midi_ready(void) { return 1; }
int usb_host_live(void) { return fm1_virt_usb_midi_connected() ? 1 : 0; }
void usb_midi_close(void) { }
int usb_midi_take(uint8_t pk[4]) { return fm1_virt_usb_midi_take(pk) ? 1 : 0; }
int usb_midi_put(const uint8_t pk[4]) { (void)pk; return 1; }
uint32_t usb_midi_lost(void) { return 0; }
void usb_tick(void) { }
void usb_by_tick(void) { }
void usb_audio_put(const int32_t *lr24, uint32_t frames) { (void)lr24; (void)frames; }
void usb_audio_rate(int mode) { (void)mode; }
void trs_midi_open(void) { }
int trs_midi_byte(void) { return -1; }
uint32_t trs_midi_count(void) { return 0; }

void adc_init(void) { }
int32_t adc_read(uint32_t ch) { return (ch == 3u) ? 600 : 1023; } /* ~85% battery, full master volume */

/* ---- SLOOP 3 Host Hooks (used when compiling fw/main.c with -DHOST) ---- */
int tw_quiet_half = 0;
void tw_loop_top(void)
{
    if (!audio_half_free()) {
        vTaskDelay(1);
    }
}
void tw_draw_cost(void) { }
void tw_charge(uint32_t ns) { (void)ns; }
uint64_t tw_ns_now(void) { return (uint64_t)esp_timer_get_time() * 1000ULL; }
