---
sidebar_position: 4
title: SLOOP 3 & FM-1 Open Adapters
---

# SLOOP 3 HAL & FM-1 Open Adapters

Alongside `felucca-bsp`, Layer 2 ships two additional adapters so **HAL/PC-Twin style firmwares** (`sloop3-hal`) and **official M-VAVE open engine firmwares** (`fm1-open`) compile unmodified to ESP32-P4.

---

## 1. `sloop3-hal` Adapter (`sdk/layer2-fm1/adapters/sloop3-hal/`)

Target repositories: **`isod89/sloop3-fm1`** and any FM-1 firmware organized around `hal/fm1/*.h`, `fw/main.c`, `engine/`, `seq/`, and `app/`.

### Compilation Strategy (Zero Upstream Edits)

When `p4_port.py` detects `sloop3-hal`, it compiles the upstream C files with:
- `-DHOST` — activates upstream's clean host-portable memory window (`uint8_t *host_win`) while keeping the real-time synth engine intact.
- `-Dapp_main=fm1_target_main` (on `fw/main.c` only) — renames the upstream entry point so `p4_port_entry.c` can initialize `fm1_virt_init(FM1_ADAPTER_SLOOP3_HAL, app_name)` and launch `fm1_target_main(0)` in a 32 KB stack FreeRTOS task on Core 0 while Core 1 runs ES8311 audio DMA.
- `-include p4_sloop3_compat.h` — supplies minimal compatibility typedefs and `execinfo.h` stub for bare-metal ESP-IDF builds.

### Implemented HAL Subsystems (`sloop3_hal_p4.c`)

#### Time & Watchdog
| Function | Behavior on ESP32-P4 |
| :--- | :--- |
| `void time_init(uint32_t mhz)` | Stores virtual LSB MHz (default 60) and binds `host_win` to `fm1_virt_flash_base() + 0x4000`. |
| `uint32_t time_ticks(void)` | Returns `(uint32_t)(esp_timer_get_time() * s_lsb_mhz)`. |
| `uint32_t time_mhz(void)` | Returns configured virtual clock MHz. |
| `void time_wait_us(uint32_t us)` | Uses `vTaskDelay()` for `>= 1000 us` (yielding to FreeRTOS) and `esp_rom_delay_us()` for sub-ms delays. |
| `void sys_wdt_feed(void)` | Calls `vTaskDelay(0)` to keep the Core 0 idle task fed. |

#### Persistent Flash & XIP Window
| Function | Behavior on ESP32-P4 |
| :--- | :--- |
| `int flash_open(void)` | Ensures `host_win` points into the persistent `fm1_stor` PSRAM mirror. Returns `0`. |
| `uint32_t flash_jedec(void)` | Returns `0x00EF4014` (Winbond W25Q80 1 MB JEDEC ID). |
| `int flash_read(uint32_t a, void *dst, uint32_t n)` | Delegates to `fm1_virt_flash_read()`. |
| `int flash_erase_start(uint32_t a)` | Delegates to `fm1_virt_flash_erase_sector()` (4 KB sector erase in `fm1_stor`). |
| `int flash_program_start(uint32_t a, const void *src, uint32_t n)` | Delegates to `fm1_virt_flash_program()`. |
| `int flash_xip_on(void)` / `flash_busy(void)` | Always ready (`1` / `0`). |

#### 240×240 RGB565 Display
| Function | Behavior on ESP32-P4 |
| :--- | :--- |
| `void lcd_init(void)` | Clears the 240×240 virtual framebuffer and flushes. |
| `void lcd_fill(int x, int y, int w, int h, uint16_t c)` | Calls `fm1_virt_lcd_fill()`. |
| `void lcd_tile_start(int x, int y, int w, int h, const void *px)` | Blits big-endian RGB565 tile via `fm1_virt_lcd_blit_be()`. |
| `int lcd_tile_busy(void)` | Returns `0` (non-blocking). |

#### Front Panel Controls & LEDs
| Function | Behavior on ESP32-P4 |
| :--- | :--- |
| `uint32_t panel_keys(void)` / `panel_buttons(void)` | Reads current 16-key and 14-button bitmasks from `fm1_virt`. |
| `uint32_t panel_key_edges(uint32_t *rel)` / `panel_button_edges(uint32_t *rel)` | Returns rising-edge press mask and writes falling-edge release mask to `*rel`. |
| `int panel_enc_take(int e)` | Consumes and returns accumulated detent delta for encoder `e` (`0..6`). |
| `void panel_led(int id, int on)` | Sets LED `id` (`0..13`) brightness to `255` or `0` (synced to Web UI at 30 Hz). |
| `void panel_glow(int id)` / `panel_level(int id, int lvl)` | Sets dim glow (`64`) or 8-step brightness (`lvl * 32`). |

#### 44.1 kHz Stereo Audio & USB-MIDI
| Function | Behavior on ESP32-P4 |
| :--- | :--- |
| `int audio_start(int32_t *buf, uint32_t half_words)` | Registers the upstream ping-pong stereo DMA buffer (`s_abuf`, `s_ahalf`). |
| `int audio_half_free(void)` | Checks `fm1_virt_audio_space() >= s_ahalf` and yields briefly if full. |
| `void audio_half_ready(void)` | Pushes the filled half-buffer into `fm1_virt_audio_push_i16()` for 44.1→48 kHz Core 1 playback. |
| `int usb_midi_rx(uint8_t pkt[4])` | Dequeues a 4-byte USB-MIDI Event Packet from `fm1_virt_midi_rx()`. |

---

## 2. `fm1-open` Adapter (`sdk/layer2-fm1/adapters/fm1-open/`)

Target repositories: Official **`m-vave/fm1_open`** and any project programming directly against `fm1_engine_control.h`.

### Public C API (`fm1_engine_control.h` → `fm1_open_p4.c`)

All functions bridge directly into Layer 1's `p4_audio`, `p4_dsp`, and `p4_controls` APIs with zero overhead:

```c
void fm1_open_engine_init(uint32_t sample_rate);
void fm1_open_note_on(uint8_t channel, uint8_t note, uint8_t velocity);
void fm1_open_note_off(uint8_t channel, uint8_t note);
void fm1_open_cc(uint8_t channel, uint8_t cc, uint8_t value);
void fm1_open_set_param(uint16_t param_id, float normalized_value);
void fm1_open_program_change(uint8_t program);
```

| Function | Layer 1 Implementation |
| :--- | :--- |
| `fm1_open_engine_init(sample_rate)` | Calls `p4_poly_synth_init(p4_poly_synth_default(), sample_rate ?: 44100)`. |
| `fm1_open_note_on(ch, note, vel)` | Posts `P4_EVT_NOTE_ON` (`vel / 127.0f`) to `p4_audio_post_event()`. |
| `fm1_open_note_off(ch, note)` | Posts `P4_EVT_NOTE_OFF` to `p4_audio_post_event()`. |
| `fm1_open_cc(ch, cc, val)` | Routes MIDI CC into `p4_controls_handle_midi_cc(cc, val / 127.0f)`. |
| `fm1_open_set_param(id, norm)` | Updates control via `p4_ctrl_set_value(id, norm, P4_CTRL_SRC_INTERNAL)`. |
| `fm1_open_program_change(prog)` | Selects waveform `prog & 3` via `P4_POLY_CTRL_WAVEFORM`. |
