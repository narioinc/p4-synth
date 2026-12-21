---
sidebar_position: 3
title: felucca-bsp Pure-C99 Adapter
---

# `felucca-bsp` Pure-C99 Adapter (`sdk/layer2-fm1/adapters/felucca-bsp/`)

The `felucca-bsp` adapter enables **zero-modification compilation** of any Felucca-derived M-VAVE FM-1 firmware (**SLOOP 1**, **JIANT FM v10.9.28**, **Skiff v2.8**, **Felucca**, **X0X**, **Melodee**) onto ESP32-P4 RISC-V.

## Pure-C99 Header Isolation Architecture

Upstream Felucca firmwares compile as a **single bare-metal unity C file** (`felucca.c`) that defines short identifiers like `HZ`, `BIT`, `memcpy`, etc. To prevent **any** macro collision with ESP-IDF / FreeRTOS headers:

- **Every `include/fm1_*.h` header is 100% pure C99** (`<stdint.h>`, `<stddef.h>` only — zero FreeRTOS or ESP-IDF includes).
- All ESP-IDF / FreeRTOS implementations live strictly inside **`felucca_bsp_p4.c`**, exposed via a minimal C99 ABI in **`felucca_bsp_p4.h`**:

```c
void     felucca_p4_lcd_cmd(uint8_t cmd);
void     felucca_p4_lcd_data(const void *data, size_t len);
uint64_t felucca_p4_time_us(void);
void     felucca_p4_delay_us(uint32_t us);
void     felucca_p4_delay_ms(uint32_t ms);
void     felucca_p4_yield_ms(uint32_t ms);
void     felucca_p4_start_timer5(void (*isr)(void));
void     felucca_p4_start_audio_pump(int32_t *buf, uint32_t half_words, void (*isr)(void));
void     felucca_p4_stop_audio_pump(void);
uint32_t felucca_p4_audio_free_half(void);
void     felucca_p4_audio_ack_half(void);
```

## Complete Drop-In Header Superset (`include/`)

| Header | Emulated Hardware / Purpose |
| :--- | :--- |
| `fm1_audio.h` | Core 1 `fm1_alnk` audio pump (prio 12) calling `fm1_alnk0_irq()` → `fm1_virt_audio_submit_q23()` |
| `fm1_timer.h` | Core 0 `fm1_t5` 1 ms task (prio 7, outranks `fm1_app` prio 5 so `fm1_ms` always ticks) |
| `fm1_lcd_hw.h` | ST7789 `CASET`/`RASET`/`RAMWR` stream decoder + `fm1_lcd_backlight()` + `fm1_padled_*` |
| `fm1_input.h` | 14-button matrix, 27-key bed, 7 encoders (`fm1_enc_take`), `fm1_in.virt`/`vtap`, LED brightness |
| `fm1_led_anim.h` | Boot LED sweep & breathing animation hooks (`fm1_led_anim_*`, `fm1_anim_*`) |
| `fm1_flash.h` / `fm1_flash_id.h` / `fm1_flash_map.h` / `fm1_xip.h` | Persistent 1 MB `fm1_stor` SPI Flash + PSRAM XIP window (`FL_XIP`, `fl_erase4k`, `fl_write`) |
| `fm1_clk.h` / `fm1_clk320.h` | Clock status stubs (`fm1_clk_mhz() -> 400`, `fm1_clk320_go() -> EALREADY`) |
| `fm1_multicore.h` / `fm1_cpu1.h` | Dual-core AC79 offload shims |
| `fm1_sys.h` / `fm1_irq.h` / `fm1_guard.h` | Watchdog yield (`fm1_wdt_feed()`), crash struct (`fm1_crash_t`), stack/guard stubs |
| `fm1_time.h` | 24 MHz virtual tick counter (`fm1_ticks()`), `fm1_micros()`, `fm1_delay_us/ms()` |
| `fm1_usb.h` / `fm1_uart.h` / `fm1_adc.h` / `fm1_gpio.h` / `fm1_cc.h` | USB SIE, TRS UART, ADC pot (`1023`), GPIO, and compiler attribute shims |
