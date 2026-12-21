#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define FM1_VIRT_LCD_WIDTH    240
#define FM1_VIRT_LCD_HEIGHT   240
#define FM1_VIRT_SAMPLE_RATE  44100
#define FM1_VIRT_NUM_BUTTONS  14
#define FM1_VIRT_NUM_KEYS     27
#define FM1_VIRT_NUM_ENCODERS 7
#define FM1_VIRT_FLASH_SIZE   (1024 * 1024) /* 1 MB Virtual NOR Flash in PSRAM */

/* Layer 1 Control IDs registered by fm1_virt for the canonical FM-1 faceplate */
#define FM1_CTRL_BTN_BASE     200 /* 200..213 = 14 FM-1 panel buttons */
#define FM1_CTRL_ENC_BASE     220 /* 220..226 = 7 FM-1 rotary encoders */

typedef enum {
    FM1_ADAPTER_FELUCCA_BSP = 0, /*!< Felucca, SLOOP v1/v2, X0X, Melodee, dxsloop */
    FM1_ADAPTER_SLOOP3_HAL,      /*!< SLOOP 3 & standalone HAL/PC-Twin firmwares */
    FM1_ADAPTER_FM1_OPEN,        /*!< Official m-vave/fm1_open & forks */
} fm1_adapter_family_t;

/**
 * @brief Initialize the Layer 2 FM-1 virtual hardware core on top of Layer 1 SDK
 *        (44.1 kHz ES8311 audio, 240x240 Virtual Display, FM-1 Layer 1 controls,
 *         USB-MIDI Host, 4-bit SDIO C6 Web UI, and 1 MB PSRAM virtual flash).
 */
esp_err_t fm1_virt_init(fm1_adapter_family_t family, const char *app_name);

/* Virtual Display (240x240 RGB565) */
void fm1_virt_lcd_fill(int x, int y, int w, int h, uint16_t rgb565);
void fm1_virt_lcd_blit_be(int x, int y, int w, int h, const uint8_t *rgb565_be);
void fm1_virt_lcd_flush(void);

/* Virtual FM-1 Panel (backed by Layer 1 p4_controls + USB-MIDI) */
uint32_t fm1_virt_buttons(void);
uint32_t fm1_virt_keys(void);
uint32_t fm1_virt_button_edges(uint32_t *released);
uint32_t fm1_virt_key_edges(uint32_t *released);
int fm1_virt_enc_take(int enc_idx);
void fm1_virt_led_set(int id, uint8_t level);

/* Virtual 44.1 kHz Stereo Audio Ring (FM-1 Q23 int32 L/R -> Layer 1 Core 1 float32) */
void fm1_virt_audio_submit_q23(const int32_t *interleaved_lr, size_t num_frames);
size_t fm1_virt_audio_free_frames(void);

/* Virtual 4-byte USB-MIDI RX Queue (Akai MPK Mini Mk4 + Web UI -> FM-1) */
bool fm1_virt_usb_midi_take(uint8_t pkt[4]);
bool fm1_virt_usb_midi_connected(void);

/* Virtual 1 MB NOR Flash (PSRAM-backed) */
uint8_t *fm1_virt_flash_base(void);
int fm1_virt_flash_read(uint32_t addr, void *dst, uint32_t len);
int fm1_virt_flash_erase_sector(uint32_t addr);
int fm1_virt_flash_program(uint32_t addr, const void *src, uint32_t len);

#ifdef __cplusplus
}
#endif
