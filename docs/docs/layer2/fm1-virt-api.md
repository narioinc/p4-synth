---
sidebar_position: 2
title: Shared Virtual Hardware Core (fm1_virt.h)
---

# Shared FM-1 Virtual Hardware Core (`fm1_virt.h`)

**Header**: [`sdk/layer2-fm1/include/p4synth_fm1/fm1_virt.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer2-fm1/include/p4synth_fm1/fm1_virt.h)  
**Source**: [`sdk/layer2-fm1/core/fm1_virt.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer2-fm1/core/fm1_virt.c)

`fm1_virt.c` is the shared virtual machine bridging all three M-VAVE FM-1 adapter families (`felucca-bsp`, `sloop3-hal`, `fm1-open`) onto the **Layer 1 SDK**. It emulates every peripheral expected by JieLi AC7016N firmwares: 44.1 kHz Q23 stereo audio DMA, 240×240 big-endian RGB565 SPI LCD tiles, 14 illuminated panel buttons, 7 quadrature encoders, 27 keys, 4-byte USB-MIDI packets, and a persistent 1 MB NOR flash XIP mirror.

---

## Audio Fixed-Point Math (`Q23` → `float32`)

M-VAVE FM-1 firmwares render stereo audio as interleaved 24-bit signed integers stored in 32-bit words (**Q1.23** format, full-scale `±2^23 = ±8,388,608`). `fm1_virt_audio_submit_q23()` converts each sample into Layer 1's normalized float32 domain via:

```text
y_float = clamp(x_q23 / 8388608.0, -1.0, +1.0)
```

and pushes stereo frames into a lock-free PSRAM audio ring buffer drained by Core 1 at exact **44,100 Hz** (matching the ES8311 PLL directly with **zero resampling artifacts**).

---

## Function-Level API Reference

### `fm1_virt_init()`
```c
esp_err_t fm1_virt_init(fm1_adapter_family_t family, const char *app_name);
```

| Parameter | Type & Range | Logical / Hardware Need |
| :--- | :--- | :--- |
| `family` | `fm1_adapter_family_t` (`FELUCCA_BSP`, `SLOOP3_HAL`, `FM1_OPEN`) | Selects adapter-specific button/encoder mapping semantics and initializes the matching Layer 1 control schema. |
| `app_name` | `const char *` (e.g. `"skiff"`, `"JIANT"`, `"sloop3-fm1"`) | Published in `p4_controls_init()` so the browser Web UI displays the active ported synth's name, initializes 44.1 kHz ES8311 audio (`speaker_pa = true`), loads the 1 MB `fm1_stor` SPI Flash partition into PSRAM XIP mirror, starts USB-MIDI Host, and starts the 4-bit SDIO link. |

---

### Virtual 240×240 RGB565 Display
```c
void fm1_virt_lcd_fill(int x, int y, int w, int h, uint16_t rgb565);
void fm1_virt_lcd_blit_be(int x, int y, int w, int h, const uint8_t *rgb565_be);
void fm1_virt_lcd_flush(void);
```

| Parameter | Type & Range | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `x`, `y`, `w`, `h` | `int` (`0..239`) | Tile destination rectangle in the 240×240 Layer 1 framebuffer. |
| `rgb565` | `uint16_t` | Native little-endian RGB565 fill color passed to `p4_gfx_fill_rect()`. |
| `rgb565_be` | `const uint8_t *` | Big-endian RGB565 byte stream produced by JieLi SPI ST7789 drivers (`hi` byte first). `fm1_virt_lcd_blit_be()` byte-swaps each pixel `(hi << 8) \| lo` into ESP32-P4 little-endian RGB565 before blitting to `p4_display_blit_rect()`. |

---

### Virtual FM-1 Front Panel & LEDs
```c
uint32_t fm1_virt_buttons(void);
uint32_t fm1_virt_keys(void);
uint32_t fm1_virt_button_edges(uint32_t *released);
uint32_t fm1_virt_key_edges(uint32_t *released);
int      fm1_virt_enc_take(int enc_idx);
void     fm1_virt_led_set(int id, uint8_t level);
```

| Parameter | Type & Range | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `released` | `uint32_t *` (optional, may be `NULL`) | Receives the falling-edge bitmask `prev & ~cur` while the return value yields the rising-edge bitmask `cur & ~prev` — atomic edge detection matching FM-1's 10 kHz GPIO scan semantics. |
| `enc_idx` | `int` (`0..6`) | Encoder index corresponding to Layer 1 control IDs `FM1_CTRL_ENC_BASE + enc_idx` (`220..226`). Atomically reads and zeroes the accumulated signed detent count so fast turns on Web UI or physical encoders never drop ticks. |
| `id` / `level` | `int` (`0..13`), `uint8_t` (`0..255`) | Maps FM-1 button LED `id` to Layer 1 `p4_ctrl_set_led(FM1_CTRL_BTN_BASE + id, level)` so blinking REC/PLAY/ARP LEDs animate live on `http://p4-synth.local`. |

---

### Virtual 44.1 kHz Stereo Audio Ring
```c
void   fm1_virt_audio_submit_q23(const int32_t *interleaved_lr, size_t num_frames);
size_t fm1_virt_audio_free_frames(void);
```

| Parameter | Type & Range | DSP / Real-Time Need |
| :--- | :--- | :--- |
| `interleaved_lr` | `const int32_t *` (`2 * num_frames` words) | Interleaved `[L0, R0, L1, R1, ...]` signed Q23 stereo samples rendered by the unmodified FM-1 synth on Core 0. Converted to float32 (`× 1/2^23`) and pushed lock-free to Core 1's DMA ring. |
| `num_frames` | `size_t` | Number of stereo frames in the submitted half-buffer (typically `64` or `128`). |

- `fm1_virt_audio_free_frames()`: Returns remaining stereo frame capacity in the Core 0 → Core 1 bridge ring so FM-1 audio loops pace themselves cleanly against ES8311 hardware playback without overflowing.

---

### Virtual 4-Byte USB-MIDI Queue
```c
bool fm1_virt_usb_midi_take(uint8_t pkt[4]);
bool fm1_virt_usb_midi_connected(void);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `pkt` | `uint8_t [4]` | Populates a standard 4-byte USB-MIDI 1.0 Event Packet synthesized from both physical USB-MIDI controllers (Akai MPK Mini Mk4) and browser Web Piano / WebMIDI inputs, letting upstream FM-1 `usb_midi_poll()` code run untouched. |

---

### Persistent 1 MB NOR Flash & PSRAM XIP Mirror
```c
uint8_t *fm1_virt_flash_base(void);
int      fm1_virt_flash_read(uint32_t addr, void *dst, uint32_t len);
int      fm1_virt_flash_erase_sector(uint32_t addr);
int      fm1_virt_flash_program(uint32_t addr, const void *src, uint32_t len);
```

| Parameter | Type & Range | Hardware / Logical Need |
| :--- | :--- | :--- |
| `addr` | `uint32_t` (`0 .. 0xFFFFF`) | Byte offset inside the 1 MB virtual NOR flash (`fm1_stor` SPI Flash partition). `fm1_virt_flash_erase_sector()` aligns `addr` to a 4 KB sector (`addr & ~0xFFFu`), erases both the PSRAM mirror (fill `0xFF`) and the real ESP32-P4 SPI Flash sector. |
| `dst` / `src` | `void *` / `const void *` | Source or destination buffer for flash reads/writes. `fm1_virt_flash_program()` emulates real NOR flash AND-masking (`mirror[i] &= src[i]`) and commits persistently to `fm1_stor` so saved songs, patterns, and patches survive power cycles. |
| `len` | `uint32_t` | Byte count bounds-checked against `FM1_VIRT_FLASH_SIZE` (1 MB). |
| *(return)* `fm1_virt_flash_base()` | `uint8_t *` | Direct zero-wait pointer to the 1 MB PSRAM mirror for FM-1 XIP pointers (`fm1_xip_ptr()` / `host_win`). |
