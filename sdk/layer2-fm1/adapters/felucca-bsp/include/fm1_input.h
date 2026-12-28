#pragma once
#include <stdint.h>
#include "p4synth_fm1/fm1_virt.h"
#include "fm1_led_anim.h"

#define FM1_NCOL 11u
#define FM1_NKEY 41u
#define FM1_NENC 7u
#define FM1_LED_PHASES 8u
#define FM1_INPUT_HZ   500u
#define FM1_OCT_BOTH   ((1u << 0) | (1u << 1))
#define FM1_INPUT_IDLE() ((void)0)

static const int8_t FM1_KEYMAP[6][FM1_NCOL] = {
    {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
    { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10},
    {11,12,13,14,15,16,17,18,19,20,21},
    {22,23,24,25,26,27,28,29,30,31,32},
    {33,34,35,36,37,38,39,40,-1,-1,-1},
    {-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1},
};

static volatile struct {
    uint32_t notes;
    uint32_t buttons;
    uint32_t virt;
    uint32_t vtap;
    uint32_t frames;
    uint32_t enc_dfr[FM1_NENC];
    int8_t   enc_dir[FM1_NENC];
} fm1_in;

static volatile uint32_t fm1_remote_btn;
static uint8_t fm1_led[FM1_NCOL];
static uint8_t fm1_led_dim[FM1_NCOL];
static uint8_t fm1_led_bg[FM1_NCOL];
static uint8_t fm1_led_breath[FM1_NCOL];
static uint8_t fm1_led_hi[FM1_NCOL];
static uint8_t fm1_led_mid[FM1_NCOL];
static uint8_t fm1_led_pwm[FM1_LED_PHASES][FM1_NCOL];
static uint8_t fm1_led_dim_div = 1u;
static volatile uint16_t fm1_led_bg_ns;
static inline void fm1_led_dim_level(uint32_t lv) { (void)lv; }
static inline uint32_t fm1_input_held(uint32_t *notes)
{
    if (notes) *notes = fm1_virt_keys();
    return fm1_virt_buttons() | fm1_remote_btn;
}
static inline int fm1_jack_phones(void) { return 1; }

static inline void fm1_input_init(void) { }
static inline void fm1_input_scan(void)
{
    fm1_in.buttons = fm1_virt_buttons() | fm1_remote_btn;
    fm1_in.notes   = fm1_virt_keys();
}
static inline void fm1_input_tick(void) { fm1_input_scan(); }
static inline int32_t fm1_enc_take(uint32_t e) { return (int32_t)fm1_virt_enc_take((int)e); }
static inline uint32_t fm1_input_edges(uint32_t *released) { fm1_input_scan(); return fm1_virt_button_edges(released); }
static inline uint32_t fm1_input_note_edges(void) { fm1_input_scan(); return fm1_virt_key_edges(NULL); }
static inline void fm1_led_key(uint32_t id, int on) { fm1_virt_led_set((int)id, on ? 255 : 0); }
static inline void fm1_led_glow(uint32_t id, int on) { fm1_virt_led_set((int)id, on ? 64 : 0); }
static inline void fm1_led_clear(void) { for (int i = 0; i < 14; i++) fm1_virt_led_set(i, 0); }
static inline void fm1_led_idle_start(uint32_t glow) { (void)glow; }
static inline int  fm1_led_idle_on(void) { return 0; }
static inline void fm1__led_lines(uint32_t m) { (void)m; }
