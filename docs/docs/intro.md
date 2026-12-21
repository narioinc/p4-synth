---
slug: /
sidebar_position: 1
title: Introduction
---

# P4-1 Synth

![P4-1 Synth Vector Poster](/img/p4-synth-poster.svg)

**P4-1 Synth** is an ultra-low-latency, dual-layer synthesizer platform targeting the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2)**. It combines a **400 MHz dual-core RISC-V ESP32-P4** (with PIE 128-bit SIMD and 32 MB PSRAM) for hard-real-time audio synthesis and USB-MIDI hosting with an onboard **ESP32-C6 Wi-Fi 6** co-processor that serves a zero-install **Web UI & Virtual Display** at `http://p4-synth.local`.

## Two-Layer Platform Design

```text
+------------------------------------------------------------------------------+
|  LAYER 2 — Universal M-VAVE FM-1 Compatibility Layer (sdk/layer2-fm1)        |
|  Zero-modification cross-compilation via `tools/p4-port/p4_port.py`          |
|  Adapters:  felucca-bsp (SLOOP 1, JIANT FM)  |  sloop3-hal  |  fm1-open      |
+--------------------------------------+---------------------------------------+
                                       |  Uses Layer 1 Audio, MIDI, Display,
                                       |  Controls, and LED feedback APIs
+--------------------------------------v---------------------------------------+
|  LAYER 1 — Native P4-1 Synth SDK (sdk/layer1)                                |
|  • Core 1 Hard-RT ES8311 Audio (48 kHz, 64-frame DMA, ~1.33 ms latency)      |
|  • ESP-DSP PIE 128-bit SIMD Primitives (Biquad, FIR, FFT, Oscillators, Env)  |
|  • Unified Physical Hardware + Web UI Control Surface (Knobs/Sliders/LEDs)   |
|  • Class-Compliant USB-MIDI 1.0 Host (tested with Akai MPK Mini Mk4)         |
|  • Pluggable Display HAL (Browser Virtual Display now, MIPI-DSI/SPI later)   |
+--------------------------------------+---------------------------------------+
                                       |  4-bit SDIO @ 10 MHz (4 KB frames,
                                       |  PackBits Hybrid RLE, 30 Hz diffing)
+--------------------------------------v---------------------------------------+
|  ESP32-C6 Companion (firmware/c6-radio) + Browser Web UI (webui/)            |
|  • SoftAP Captive Portal (P4-1-Synth-Setup) -> STA mDNS (p4-synth.local)     |
|  • Live 240x240 Virtual Display (~31-89 ms full screen, 60 FPS rAF canvas)   |
|  • Dynamic Hardware Widget Panel + Virtual Piano + Wi-Fi OTA (/api/ota/c6)   |
+------------------------------------------------------------------------------+
```

## Verified Live Hardware Matrix

All firmwares below have been compiled with **zero modifications to upstream source repositories** and verified live on the Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) with an **Akai MPK Mini Mk4** connected via USB-A:

| Firmware | Adapter Family | Upstream Repo | Verified Live Status |
| :--- | :--- | :--- | :--- |
| **P4-NOVA (Default)** | Layer 1 Native | `firmware/p4-base` | 4-track groovebox (VA-Poly, 4-Op FM, PSRAM WAV Sampler, 8-voice Drums), SD Tape Recorder, 5-page UI (67 ms) |
| **SLOOP 3** | `sloop3-hal` | `isod89/sloop3-fm1` | Full 240×240 screen, live groovebox audio, 21/21 controls + blinking LEDs |
| **SLOOP 1** | `felucca-bsp` | `isod89/sloop-fm1` | Full 240×240 screen (~76 ms), live audio, 21/21 controls, 0 xruns |
| **JIANT FM v10.9.28** | `felucca-bsp` | `juanjiant-bit/JIANT` | Full 240×240 screen (**31 ms**, 13.5 KB), 6-track engines + audio, 0 xruns |
| **Skiff v2.8** | `felucca-bsp` | `illuminus5/skiff` | Zero-edit port with auto PSRAM BSS (`.pool`/`.ramx` in 32 MB PSRAM) |
| **FM-1 Open** | `fm1-open` | `m-vave/fm1_open` | Adapter integrated in `p4-port` |

## 60-Second Quickstart

```bash
# 1. Build everything (P4 base firmware, Web UI bundle, C6 firmware, Docusaurus)
python3 scripts/build.py all

# 2. Flash ESP32-P4 base synth over USB-C
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# 3. Provision Wi-Fi (or connect to SoftAP 'P4-1-Synth-Setup' at 192.168.4.1)
python3 scripts/build.py set-wifi --port /dev/ttyACM0 --ssid "YourSSID" --pass "YourPass"

# 4. Open the Virtual Display & Control Surface in your browser
open http://p4-synth.local

# 5. Port & flash ANY unmodified M-VAVE FM-1 firmware (example: JIANT FM)
python3 tools/p4-port/p4_port.py build https://github.com/juanjiant-bit/JIANT.git --flash /dev/ttyACM0
```
