---
sidebar_position: 2
title: System Architecture
---

# System Architecture

P4-1 Synth is architected for **deterministic, glitch-free audio** while simultaneously streaming a live **240×240 virtual display**, **21+ interactive hardware/web controls**, and **USB-MIDI 1.0** traffic.

## Dual-Chip & Dual-Core Partitioning

```text
+-----------------------------------------------------------------------+
|  ESP32-P4 (400 MHz Dual-Core RISC-V, 768 KB SRAM, 32 MB PSRAM)        |
|                                                                       |
|  CORE 1 (Hard Real-Time Audio)        CORE 0 (I/O, UI, Transport)     |
|  +-----------------------------+      +-----------------------------+ |
|  | p4_audio_task (prio 20)     |      | p4_usb_midi (prio 8)        | |
|  |  - ES8311 I2S DMA (64 fr)   |      |  - USB-HS Host / CH334 Hub  | |
|  |  - Lock-free SPSC event Q   |<-----|  - MIDI 1.0 packet parser   | |
|  |  - Layer 1 DSP callback     |      +-----------------------------+ |
|  |    OR Layer 2 FIFO pull     |      | p4_sdio_link (prio 6)       | |
|  +-----------------------------+      |  - RX-first C6 ctrl/key Q   | |
|  | fm1_alnk (prio 12, L2 only) |      |  - 30 Hz PackBits RLE FB TX | |
|  |  - Felucca/JIANT synth ISR  |      |  - 30 Hz LED / 10 Hz Telem  | |
|  +-----------------------------+      +-----------------------------+ |
|                                       | fm1_t5 (prio 7, L2 only)    | |
|                                       | fm1_app / app_main (prio 5) | |
|                                       +-----------------------------+ |
+---------------------------------------+-------------------------------+
                                        | 4-bit SDIO @ 10 MHz (4 KB)
+---------------------------------------v-------------------------------+
|  ESP32-C6 (Wi-Fi 6 Companion, 512 KB SRAM, 8 MB Flash)                |
|  • sdio_slave_rx_task (14×4 KB DMA RX buffers, immediate recycle)     |
|  • ESP-IDF HTTP + WebSocket Server (TCP_NODELAY, WIFI_PS_NONE)        |
|  • Embedded single-file Vite Web UI bundle + /api/ota/c6 + /api/wifi  |
+-----------------------------------------------------------------------+
```

## Why This Core Pinning Matters

1. **Core 1 is dedicated to Audio**: `p4_audio_task` runs at priority `20` on Core 1, servicing 64-frame stereo I2S DMA buffers at 48 kHz (**1.33 ms** hardware buffer latency). No Wi-Fi, USB, or display compression code ever executes on Core 1.
2. **Lock-Free Cross-Core Messaging**:
   - USB-MIDI events and Web UI virtual keyboard/control changes arrive on Core 0 and are pushed into a **lock-free SPSC ring buffer** (`p4_audio_post_event()`). Core 1 drains events at the start of every 64-frame audio block with zero mutex contention.
   - In Layer 2 (`felucca-bsp` / `sloop3-hal`), the ported FM-1 synth renders into a lock-free stereo float FIFO (`fm1_virt_audio_submit_q23()`), which Core 1 reads smoothly inside the Layer 1 audio callback.
3. **Priority Hierarchy on Core 0**:
   - `p4_usb_midi` (prio `8`) — handles USB-HS host events with sub-millisecond jitter.
   - `fm1_t5` (prio `7`, `felucca-bsp` only) — outranks `fm1_app` so the 1 ms `fm1_ms` system clock always advances even inside upstream busy-wait loops (`while (fm1_ms - m < 15)`).
   - `p4_sdio_link` (prio `6`) — drains all incoming C6 Web UI button/key packets before sending display stripes.
   - `fm1_app` / user UI loop (prio `5`) — runs the synth's UI state machine and draws into the PSRAM framebuffer.

## Memory Architecture (SRAM vs PSRAM)

Internal DMA-capable SRAM on ESP32-P4 is precious when running USB Host + 4-bit SDIO + large ported FM-1 firmwares (such as JIANT FM's 6-track synth pools).

| Region | Allocation |
| :--- | :--- |
| **Internal DMA SRAM** | I2S audio DMA buffers, USB Host endpoint descriptors (`USBH`), SDIO TX/RX aligned 4 KB buffers, FreeRTOS task stacks, Layer 2 `.bss`/`.pool`/`.lowram` |
| **32 MB External PSRAM** | `p4_display` 240×240 RGB565 framebuffer (`115.2 KB`, allocated via `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`) and large native Layer 1 wavetable/sample/delay buffers |

> Keeping the 115.2 KB framebuffer in PSRAM preserves internal SRAM so USB-MIDI host endpoint allocation (`USBH: EP Alloc`) never fails even when running memory-heavy FM-1 firmwares like SLOOP 1 and JIANT FM.
