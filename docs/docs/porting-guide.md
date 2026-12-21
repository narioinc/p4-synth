---
sidebar_position: 2
title: Porting Internals & Adding New Firmwares
---

# Porting Internals & Developer Guide

This guide explains the exact mechanisms `tools/p4-port/p4_port.py` and `sdk/layer2-fm1` use to compile unmodified JieLi AC7916A (`pi32v2`) firmwares for ESP32-P4 RISC-V, and how to extend Layer 2 when a brand-new FM-1 firmware introduces new HAL calls or build generators.

## How Each Adapter Works Under the Hood

### 1. `felucca-bsp` (`sloop-fm1`, `JIANT FM`, `Felucca`, `X0X`, `Melodee`)

Felucca-family firmwares compile as a **single unity translation unit** (`firmware/src/felucca.c` `#include`s all `.c` modules and `../hal/fm1_*.h` headers) and generate C header tables via Python scripts in `tools/`.

To compile them with **zero upstream edits**, `p4_port.py` performs five out-of-tree steps:

1. **Out-of-Tree Asset Generation**: Runs every upstream generator present in `repo/tools/` (using the ESP-IDF Python venv with `Pillow` and `fonttools`) into `.p4-port-build/projects/<app>/gen/`:
   - SLOOP 1 / Felucca: `gen_font.py`, `gen_icons.py`, `gen_tables.py`, `gen_samples.py`, `gen_drumkits.py`, `gen_fm6_patches.py`, `gen_logo.py`.
   - JIANT FM: `gen_aa_font.py --preset jiant-lab`, `gen_px_font.py`, `gen_aa_icons.py`, `gen_aa_keycaps.py`, `gen_ui_palettes.py`, `gen_ui_shapes.py`, `gen_lyrics.py`, `gen_drum_maps.py`.
2. **Per-File Symlink Overlay (`virt/src` + `virt/hal`)**: Creates a real directory `virt/src/` containing symlinks to every file in `upstream/firmware/src/`, alongside a symlink `virt/hal -> sdk/layer2-fm1/adapters/felucca-bsp/include`. This forces relative includes like `#include "../hal/fm1_usb.h"` inside upstream files to resolve to our P4 Layer 2 headers instead of JieLi bare-metal register headers.
3. **Out-of-Tree Unity Wrapper (`felucca_p4_wrap.c`)**: Namespaces upstream bare-metal `libc.c` (`#define memcpy felucca_memcpy`, `memcmp`, `memset`) before `#include "felucca.c"` so it does not clash with ESP-IDF's newlib/ROM `memcpy`.
4. **ST7789 SPI Stream Decoder (`felucca_bsp_p4.c`)**: Intercepts `fm1_lcd_send_cmd()` (`0x2A` CASET, `0x2B` RASET, `0x2C` RAMWR) and `fm1_lcd_send_data()`, byte-swaps big-endian RGB565 pixels, and blits them into Layer 1's `p4_display` framebuffer.
5. **ESP-IDF Linker Fragment (`p4_felucca.lf`)**: Maps JieLi custom ELF sections (`.rt_text`, `.ram_text`, `.c1_text`, `.hot_text` → `flash_text`; `.lowram`, `.lowbuf`, `.pool` → `dram0_bss`) without editing upstream `__attribute__((section(...)))` annotations.

### 2. `sloop3-hal` (`isod89/sloop3-fm1`)

SLOOP 3 separates its portable synth/sequencer/UI C files (`engine/`, `seq/`, `app/`, `fw/main.c`) from its hardware HAL (`hal/fm1/`).

1. `p4_port.py` compiles all upstream `.c` files with `-DHOST` (and `-Dapp_main=fm1_target_main -include p4_sloop3_compat.h` on `fw/main.c` so it doesn't collide with ESP-IDF's `app_main()`).
2. `sdk/layer2-fm1/adapters/sloop3-hal/sloop3_hal_p4.c` implements SLOOP 3's HAL contract (`time_init`, `tw_ns_now`, `audio_init`, `lcd_blit`, `panel_read`, `panel_led`, `panel_glow`, `adc_read`, `flash_open`, `usb_midi_take`) on top of `fm1_virt`.
3. `p4_sloop3.lf` maps JieLi sections (`tw_xt`, `.xtext.seq` → `flash_text`; `.lowbss`, `twlow`, `.bootbss` → `dram0_bss`).

### 3. `fm1-open` (`m-vave/fm1_open`)

`sdk/layer2-fm1/adapters/fm1-open/fm1_open_p4.c` provides the `fm1_engine_control.h` C interface and bridges `app/` sources directly onto `fm1_virt`.

---

## Porting a New FM-1 Firmware (Step-by-Step)

When a new community FM-1 firmware is released:

1. **Test Auto-Detection & Build**:
   ```bash
   python3 tools/p4-port/p4_port.py detect <github-url-or-local-path>
   python3 tools/p4-port/p4_port.py build <github-url-or-local-path> --flash /dev/ttyACM0
   ```
2. **If Missing Generated Headers**: Inspect the upstream `tools/build.py` (or `Makefile`) for new `gen_*.py` scripts and add them to `gen_cmds` in `tools/p4-port/p4_port.py`.
3. **If Missing HAL Symbols**: Add the missing inline stub or `fm1_virt` bridge function to the corresponding header under `sdk/layer2-fm1/adapters/<adapter>/include/` — **never edit the upstream repo**.
4. **If Linker Reports an Unplaced Orphan Section**: ESP-IDF v6.1 enforces strict orphan section placement (`error: unplaced orphan section '.foo'`). Add `.foo+` to `p4_felucca.lf` or `p4_sloop3.lf` in `tools/p4-port/p4_port.py`.

## Critical Engineering Lessons (Real-World Gotchas)

| Symptom | Root Cause | Solution in Layer 2 |
| :--- | :--- | :--- |
| **`error: expected identifier before numeric constant` on variable named `HZ`** | ESP-IDF FreeRTOS headers define `#define HZ 100` | `#undef HZ` at the end of `felucca-bsp/include/fm1_time.h` |
| **Buttons / screen freeze after first frame (`felucca-bsp`)** | Upstream `while (fm1_ms - m < 15u)` busy-waits on `fm1_ms` incremented by `fm1_timer5_irq()` | `fm1__timer5_task` runs at priority **7** (outranking `fm1_app` at priority **5**) |
| **Core 0 Watchdog timeout (`IDLE0` starved by `fm1_alnk`)** | Audio synthesis pump running on Core 0 starves UI + SDIO | `fm1_alnk` is pinned to **Core 1** (priority 12) and yields if no audio half-buffer was submitted |
| **`USBH: EP Alloc error: ESP_ERR_NO_MEM`** | Large upstream `.bss`/`.pool` + 115 KB framebuffer exhausted internal DMA SRAM | `p4_display` allocates its 240×240 framebuffer in **32 MB PSRAM** (`MALLOC_CAP_SPIRAM`) |
| **Silent or quiet FM-1 audio** | FM-1 firmwares output signed 24-bit Q23 attenuated ~12 dB for the tiny internal speaker | `fm1_virt_audio_submit_q23()` applies **+12 dB** (`4.0f / 8388608.0f`) + `tanhf` soft-clipping |
