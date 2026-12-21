---
sidebar_position: 6
title: Roadmap & Next Steps
---

# Roadmap & Next Steps

This page tracks the planned next phases of development for **P4-1 Synth** across **Layer 1 (`sdk/layer1`)**, **Layer 2 (`sdk/layer2-fm1` + `p4-port`)**, **ESP32-C6 / Web UI**, and **Hardware Integration**.

---

## Audit: Remaining `felucca-bsp` HAL Gaps

To make `p4-port` completely hands-off across all community M-VAVE FM-1 forks (Felucca, SLOOP 1/2, JIANT FM, Melodee, X0X, SMK-37), the following HAL surfaces remain to be completed or backed by real P4 peripherals:

### Missing Headers & Public Symbols
| Header | Missing Symbols / Gaps | Impact |
| :--- | :--- | :--- |
| **`fm1_flash_map.h`** | Region layout constants (`FL_JEDEC_OK`, `FL_OTA`) | Forks inspecting flash partitions or storage layout |
| **`fm1_led_anim.h`** | `fm1_anim_bright`, `fm1_anim_level`, `fm1_anim_q` | Power-on LED sweeps & breathing animations |
| **`fm1_lcd_hw.h`** | `fm1_padled_send`, `fm1_padled_done` | Extended RGB/pad LED chains |
| **`fm1_sys.h`** | `fm1_core_reset`, `fm1_enter_update`, `fm1_updata_parm_clear`, `fm1_peek8` | Reboot/bootloader menu items & diagnostics |
| **`fm1_irq.h`** | `fm1_fault`, `fm1_fault_c`, `fm1_core1_fault_c`, `fm1_fatal_common` | Crash screen / fault handler hooks |
| **`fm1_usb.h`** | `fm1_usb_ep4_rxbuf`, bidirectional SysEx ring | Enables upstream Web Editor SysEx (`editor.c`) & MIDI Out |
| **`smk_input.h`** | SMK-37 Pro/Elite 37-key + 16-pad HAL | Enables porting SMK-37 firmware variants |

### Stubbed Subsystems Needing Real P4 Backends
1. **Persistent Flash Storage (`fm1_flash.h`)**: Currently RAM-only — needs a dedicated **2 MB ESP32-P4 SPI Flash partition (`fm1_storage`)** so saved songs, patterns, and presets survive reboot.
2. **Bidirectional USB-MIDI + SysEx (`fm1_usb.h`)**: Enables MIDI Clock Out and SLOOP/JIANT Web Editor SysEx over WebSocket.
3. **Hardware TRS MIDI IN/OUT (`fm1_uart.h`)**: Map to an ESP32-P4 UART at `31,250` baud for 3.5 mm TRS MIDI breakout boards.
4. **Parallel Dual-Core Offload (`fm1_multicore.h` / `fm1_cpu1.h`)**: Map `fm1_mc_run()` to a Core 1 worker task for heavy multi-track firmwares.

---

## Achieving True "1-Command, Zero-Maintenance" Porting (`p4-port v2`)

Four architectural upgrades eliminate per-firmware manual tweaks permanently:

1. **Pure-C99 HAL Isolation (Zero Macro Collisions)**: Strip all ESP-IDF / FreeRTOS `#include`s out of `sdk/layer2-fm1/adapters/felucca-bsp/include/fm1_*.h` and place all ESP-IDF implementations inside `felucca_bsp_p4.c`. Prevents macros like `HZ`, `BIT`, `MIN`, `MAX` from colliding with bare-metal FM-1 C code.
2. **Dynamic Upstream Asset Generator Runner**: Instead of a hardcoded list of `gen_*.py` scripts in `p4_port.py`, import the upstream repo's own `tools/build.py` in a subprocess, redirect `GEN`/`OUT` to `.p4-port-build/projects/<app>/gen/`, and invoke `build.generate()` directly (with a `Makefile`/`build.sh` fallback).
3. **Automatic Linker Section Discovery**: Scan upstream `__attribute__((section("...")))` directives (and/or compiled `.o` sections via `readelf -S`) to auto-emit `p4_auto_sections.lf`, routing custom executable sections to `flash_text` and writable sections to `dram0_bss`.
4. **Universal HAL Superset + Optional `.p4-port.yml` Manifest**: Cover 95%+ of FM-1 repos with zero config while allowing optional declarative overrides for exotic forks.

---

## Phased Development Roadmap

### Phase 6 — Universal `p4-port v2` & Persistent FM-1 Storage (Layer 2) ✅
- [x] Refactor `felucca-bsp/include/fm1_*.h` to pure C99 headers backed by `felucca_bsp_p4.c`
- [x] Complete `felucca-bsp` superset (`fm1_flash_map.h`, `fm1_led_anim.h`, `fm1_clk.h`, `fm1_padled_*`, `fm1_sys.h`, `fm1_irq.h`)
- [x] Dynamic upstream `tools/build.py:generate()` runner in `p4_port.py`
- [x] Automatic `.lf` linker fragment generator routing custom code to `flash_text` and large BSS pools (`.pool`/`.ramx`/`.lowram`) to 32 MB PSRAM (`extern_ram`)
- [x] Real 1 MB `fm1_stor` SPI Flash partition backing `fm1_flash.h` and `sloop3_hal_p4.c` with PSRAM XIP mirror
- [x] Verify 1-command zero-modification builds across 4+ repos (SLOOP 1, SLOOP 3, JIANT FM v10.9.28, Skiff v2.8)

### Phase 7 — Layer 1 Audio, microSD & P4-NOVA Showcase Synth ✅
- [x] **P4-NOVA Flagship 4-Track Groovebox (`firmware/p4-base` & `examples/p4-nova`)**: VA-Poly, 4-Op FM, PSRAM WAV Sampler, 8-voice Hybrid Drums, 16-step Sequencer + Euclidean `GEN` + Arp, Ping-Pong Delay & Stereo Reverb, 5-page 240×240 UI
- [x] **microSD Storage & Direct-to-SD Tape Recorder (`p4_sdcard.h`)**: SDMMC Slot 0 (`GPIO39–44` + LDO4), auto-scaffolded `/samples`, `/drums`, `/projects`, `/recordings`, PSRAM WAV loader, lock-free 512 KB 48 kHz Stereo WAV recorder
- [x] **Onboard Speaker PA (`NS4150B` on `GPIO53`)**: Automatic headset-detect mute switching in hardware
- [x] **Expanded MIDI Engine (`p4_usb_midi.h` & `p4_uart_midi.h`)**: USB-MIDI Bulk OUT (Note, CC, Realtime Clock/Start/Stop, fragmented SysEx) + hardware 31,250-baud TRS/DIN UART MIDI IN/OUT
- [x] **ES8311 Full-Duplex Line-In / Mic Capture (`p4_audio.h`)**: Opt-in `enable_audio_in = true` on `I2S DIN = GPIO11` with `p4_audio_in_left/right()` for live sampling, vocoding, and FX-through
- [x] **Preset & Patch Bank Manager (`p4_storage.h`)**: Named JSON preset banks under `/sdcard/presets/<bank>/<name>.json` with automatic Web UI + Core 1 parameter replay
- [x] **Layer 1 Master Gain Boost (`p4_audio_set_gain()`)**: Default `2.2×` soft-limited output boost + live `Gain` knob across P4-NOVA, P4-Granular, and P4-FM8

### Phase 8 — Physical Hardware Control Surface, Touch & Display Sinks (Layer 1) ✅
- [x] **Pluggable Touch Input Subsystem (`p4_touch.h`)**: Protocol-agnostic touch source interface (`p4_touch_register_source()` / `p4_touch_inject_raw()` / `p4_touch_inject_point()`) supporting I2C capacitive controllers (GT911 / FT5x06 on Waveshare MIPI-DSI IPS displays), SPI resistive touch (XPT2046), custom drivers, and browser Virtual Display pointer/touch over SDIO (`0x0A`) with calibration/rotation, 5-point tracking, and unified `p4_touch_event_t` (`DOWN`, `MOVE`, `UP`, `TAP`, `LONG_PRESS`)
- [x] **Physical Control Drivers (`p4_controls.c`)**: Debounced GPIO buttons, quadrature encoders, ESP32-P4 `adc_oneshot` pots/faders with IIR smoothing, FSR pressure-sensitive pads, and custom hardware read hooks
- [x] **Bidirectional Hardware ↔ Web UI Sync**: Physical hardware, touch, and USB-MIDI CC changes mirror live to the browser via `p4_sdio_link_send_ctrl()`, and firmware LED states mirror to both physical LED GPIOs and Web UI
- [x] **Physical Display Sinks (`p4_display_sinks.h`)**: Ready-to-use **SPI ST7789 (240×240)** driver (`p4_display_attach_st7789()`) and universal **`esp_lcd_panel_handle_t` adapter** (`p4_display_attach_esp_lcd_panel()`) for Waveshare 4"/5"/7" MIPI-DSI IPS displays mirroring the browser Virtual Display simultaneously

### Phase 9 — Multi-Firmware Switcher & Web UI Studio (C6 + Web UI) ✅
- [x] **Multi-Slot Synth Launcher (16 MB Flash)**: 3 × 3 MB OTA slots (`ota_0`, `ota_1`, `ota_2`) via `p4_ota.h`, `GET /api/slots`, `POST /api/slots/switch`, and the **Synths** switcher modal on `http://p4-synth.local`
- [x] **Wireless ESP32-P4 OTA**: Upload P4 `.bin` images from the browser or `curl` (`POST /api/ota/p4?slot=1&boot=1`) → C6 → 4-bit SDIO (per-chunk ACK flow control) → P4 OTA slot
- [x] **Web MIDI Bridge**: Route MIDI controllers plugged into a laptop/phone directly to the P4-1 Synth via browser `navigator.requestMIDIAccess()` over WebSocket (Note On/Off + CC)
- [x] **Web UI Studio Enhancements**: Full-screen Virtual Display (`⛶`), interactive pointer/touch canvas (`p4_touch`), and mobile/tablet responsive layout

### Phase 10 — Packaging, Releases & Community Ecosystem ✅
- [x] **Automated GitHub Releases (`.github/workflows/release.yml`)**: Tag-triggered CI building and publishing pre-built `.bin` bundles (`p4-nova`, `p4-granular`, `p4-synth-esp32c6`) with SHA256 checksums
- [x] **1-Command Synth Project Scaffolder (`tools/p4-new/p4_new.py`)**: Generates a complete Layer 1 ESP-IDF synth project with Core 1 audio, Web UI controls, USB-MIDI, `p4_touch`, and 3-slot OTA
- [x] **Layer 1 Reference Synths (`examples/`)**: Flagship ***P4-NOVA*** (`examples/p4-nova/`), ***P4-Granular*** (`examples/p4-granular/` — 16-grain PSRAM cloud), and ***P4-FM8*** (`examples/p4-fm8/` — 6-voice × 8-operator polyphonic FM)
- [x] **Open-Source Hardware Carrier Board Reference (`hardware/carrier-rev1/`)**: Conflict-free Waveshare Rev 1.2 GPIO pinout, BOM (~$18), TRS Type-A MIDI schematic notes, and drop-in `p4_carrier_board.h` header for encoders, pots, buttons, and SPI/MIPI-DSI displays
