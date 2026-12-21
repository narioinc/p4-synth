---
sidebar_position: 1
title: Layer 2 FM-1 Compatibility
---

# Layer 2 — Universal M-VAVE FM-1 Compatibility (`sdk/layer2-fm1`)

**Layer 2** allows developers and musicians to take **any unmodified M-VAVE FM-1 firmware repository** (written for the JieLi AC7916A / `pi32v2` chipset) and compile it directly to the **ESP32-P4 RISC-V** architecture with **zero edits to upstream source code**.

## One-Command Porting (`tools/p4-port/p4_port.py`)

```bash
# Auto-detect adapter family of any local or GitHub FM-1 repository
python3 tools/p4-port/p4_port.py detect https://github.com/juanjiant-bit/JIANT.git

# Compile & flash unmodified JIANT FM v10.9.28 to ESP32-P4
python3 tools/p4-port/p4_port.py build https://github.com/juanjiant-bit/JIANT.git --flash /dev/ttyACM0

# Compile & flash unmodified SLOOP 3 (sloop3-hal)
python3 tools/p4-port/p4_port.py build https://github.com/isod89/sloop3-fm1.git --flash /dev/ttyACM0

# Compile & flash unmodified SLOOP 1 (felucca-bsp)
python3 tools/p4-port/p4_port.py build https://github.com/isod89/sloop-fm1.git --flash /dev/ttyACM0
```

Every build is generated completely **out-of-tree** under `.p4-port-build/projects/<name>/` so `git status` inside the upstream repository remains 100% clean.

## Supported FM-1 Adapter Families

`p4-port` detects the firmware's HAL/BSP architecture automatically:

| Adapter Family | Detection Signature | Compatible Firmwares | Live Hardware Status |
| :--- | :--- | :--- | :--- |
| **`felucca-bsp`** | `firmware/hal/fm1_lcd_hw.h` or `boards/fm1/fm1_lcd.h` | **SLOOP 1**, **SLOOP 2**, **JIANT FM (v10.9.28)**, **Felucca**, **X0X**, **Melodee** | Verified live (`sloop-fm1` & `JIANT v10.9.28`) |
| **`sloop3-hal`** | `hal/fm1/board.h` + `fw/main.c` | **SLOOP 3** (`isod89/sloop3-fm1`) and HAL-structured ports | Verified live (`sloop3-fm1`) |
| **`fm1-open`** | `sdk/include/fm1_engine_control.h` + `app/board` | **`m-vave/fm1_open`** official SDK firmwares | Integrated in `p4-port` |

## How `fm1_virt` Bridges FM-1 Hardware onto Layer 1

All three adapters target a single shared virtual machine core (`sdk/layer2-fm1/core/fm1_virt.c`), which maps every M-VAVE FM-1 peripheral onto Layer 1 SDK services:

| M-VAVE FM-1 Hardware | Layer 2 Virtualization (`fm1_virt.c`) | Layer 1 Target |
| :--- | :--- | :--- |
| **ALNK0 24-bit Q23 Audio DAC** | Lock-free stereo ring buffer (`fm1_virt_audio_submit_q23`) with **+12 dB makeup gain** and `tanhf` soft-clipping | Core 1 `p4_audio` ES8311 3.5 mm jack |
| **ST7789 240×240 SPI LCD** | Big-endian RGB565 blit & ST7789 `CASET`/`RASET`/`RAMWR` stream decoder | `p4_display` PSRAM framebuffer → Virtual Display Web UI |
| **14 Panel Buttons + LEDs** | Registered as `P4_WIDGET_BUTTON` (`IDs 200–213`: `OCT-`, `OCT+`, `FX`, `SEL`, `ENV`, `LFO`, `EDIT`, `GLO`, `HOME`, `SAVE`, `ARP`, `SEQ`, `PLAY`, `REC`) with live `.lit`/`.glow` LED sync | `p4_controls` → Browser Web UI & optional physical GPIO |
| **7 Rotary Encoders** | Registered as `P4_WIDGET_ENCODER` (`IDs 220–226`: `SELECT`, `ALGO`, `KNOB 1–4`, `PRESETS`) with atomic detent accumulator | `p4_controls` → Browser Web UI & optional physical encoders |
| **27-Key Matrix + USB-MIDI** | Maps both connected USB-MIDI controllers (e.g. **Akai MPK Mini Mk4**) and the browser Web Piano into both the FM-1 4-byte USB-MIDI RX ring and virtual key matrix (`F3..G5`) | `p4_usb_midi` + `p4_sdio_link` |
| **Master Volume Pot (ADC)** | Returns full-scale (`1023`) to FM-1 firmware; master volume is controlled cleanly via ES8311 DAC gain | `p4_audio_set_volume()` |
| **Flash Storage (Projects/Presets)** | Emulated in RAM/PSRAM flash window (or NVS-backed partition) | ESP32-P4 PSRAM / NVS |
