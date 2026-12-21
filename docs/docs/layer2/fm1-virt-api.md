---
sidebar_position: 2
title: fm1_virt Core API (fm1_virt.h)
---

# Layer 2 Virtual Hardware Core (`fm1_virt.h`)

`sdk/layer2-fm1/core/fm1_virt.c` is the shared virtual machine that bridges **all three FM-1 adapter families** (`felucca-bsp`, `sloop3-hal`, `fm1-open`) onto the Layer 1 SDK.

## Constants & Adapter Enum

```c
#define FM1_VIRT_LCD_WIDTH    240
#define FM1_VIRT_LCD_HEIGHT   240
#define FM1_VIRT_SAMPLE_RATE  44100
#define FM1_VIRT_NUM_BUTTONS  14
#define FM1_VIRT_NUM_KEYS     27
#define FM1_VIRT_NUM_ENCODERS 7
#define FM1_VIRT_FLASH_SIZE   (1024 * 1024) /* 1 MB persistent 'fm1_stor' flash */

#define FM1_CTRL_BTN_BASE     200 /* IDs 200..213 -> 14 FM-1 panel buttons */
#define FM1_CTRL_ENC_BASE     220 /* IDs 220..226 -> 7 FM-1 rotary encoders */

typedef enum {
    FM1_ADAPTER_FELUCCA_BSP = 0, /* Felucca, SLOOP 1/2, JIANT FM, Skiff, X0X, Melodee */
    FM1_ADAPTER_SLOOP3_HAL,      /* SLOOP 3 & standalone HAL firmwares */
    FM1_ADAPTER_FM1_OPEN,        /* Official m-vave/fm1_open SDK */
} fm1_adapter_family_t;
```

---

## Function-Level API Reference

### Lifecycle
```c
esp_err_t fm1_virt_init(fm1_adapter_family_t family, const char *app_name);
```
Initializes Layer 1 runtime at `44,100 Hz` / `64` frames, loads the persistent 1 MB `fm1_stor` SPI Flash partition into a PSRAM XIP mirror, registers all 21 canonical FM-1 controls (`14` buttons + `7` encoders), starts Core 1 ES8311 audio (with onboard NS4150B speaker PA enabled), starts USB-MIDI 1.0 Host, and brings up the 4-bit SDIO link to ESP32-C6.

### Virtual 240×240 Display
```c
void fm1_virt_lcd_fill(int x, int y, int w, int h, uint16_t rgb565);
void fm1_virt_lcd_blit_be(int x, int y, int w, int h, const uint8_t *rgb565_be);
void fm1_virt_lcd_flush(void);
```
- `fm1_virt_lcd_blit_be()` byte-swaps big-endian ST7789 SPI pixel streams into native little-endian RGB565 and writes directly into Layer 1's PSRAM `p4_display` framebuffer (non-blocking — `p4_sdio_link` harvests dirty bands at 30 Hz).

### Virtual FM-1 Panel & LED Feedback
```c
uint32_t fm1_virt_buttons(void);
uint32_t fm1_virt_keys(void);
uint32_t fm1_virt_button_edges(uint32_t *released);
uint32_t fm1_virt_key_edges(uint32_t *released);
int      fm1_virt_enc_take(int enc_idx);
void     fm1_virt_led_set(int id, uint8_t level);
```
- `fm1_virt_button_edges()` returns newly pressed button bits (`0..13`) and optionally fills `*released`.
- `fm1_virt_enc_take(enc_idx)` atomically reads and clears accumulated rotary detents for encoder `0..6`.
- `fm1_virt_led_set(id, level)` drives `p4_ctrl_set_led(FM1_CTRL_BTN_BASE + id, level)` so firmware `PLAY`/`REC`/`ARP` LEDs illuminate live in the Web UI.

### Virtual 44.1 kHz Audio FIFO (Q23 → Float32)
```c
void   fm1_virt_audio_submit_q23(const int32_t *interleaved_lr, size_t num_frames);
size_t fm1_virt_audio_free_frames(void);
```
- Converts FM-1 signed 24-bit right-justified Q23 samples (`±8,388,608`) with **+12 dB makeup gain** (`4.0f / 8388608.0f`) and `tanhf()` soft-clipping into a lock-free stereo float FIFO consumed by Core 1's `p4_audio` callback.

### Virtual USB-MIDI RX Ring
```c
bool fm1_virt_usb_midi_take(uint8_t pkt[4]);
bool fm1_virt_usb_midi_connected(void);
```
Delivers raw 4-byte USB-MIDI 1.0 packets from both physical USB-MIDI controllers (Akai MPK Mini Mk4) and the browser Web Piano directly to the ported FM-1 firmware.

### Persistent 1 MB NOR Flash (`fm1_stor` Partition)
```c
uint8_t *fm1_virt_flash_base(void);
int      fm1_virt_flash_read(uint32_t addr, void *dst, uint32_t len);
int      fm1_virt_flash_erase_sector(uint32_t addr);
int      fm1_virt_flash_program(uint32_t addr, const void *src, uint32_t len);
```
- Reads execute directly from the 1 MB PSRAM XIP mirror (`0`-latency).
- Sector erases (`4096`-byte aligned) and NOR-semantics (`&=`) programs commit immediately to the ESP32-P4 SPI Flash `fm1_stor` partition so saved songs, patterns, and presets survive power cycles.
