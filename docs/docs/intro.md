---
slug: /
sidebar_position: 1
title: Introduction
---

import LandingBanners from '@site/src/components/LandingBanners';

# P4-1 Synth

![P4-1 Synth Vector Poster](/img/p4-synth-poster.svg)

**P4-1 Synth** is an ultra-low-latency, dual-layer synthesizer platform targeting the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2)**. It combines a **400 MHz dual-core RISC-V ESP32-P4** (with PIE 128-bit SIMD and 32 MB PSRAM) for hard-real-time audio synthesis and USB-MIDI hosting with an onboard **ESP32-C6 Wi-Fi 6** co-processor that serves a zero-install **Web UI & Virtual Display** at `http://p4-synth.local`.

<LandingBanners />

## Platform Highlights

- **Layer 1 Native SDK (`sdk/layer1`)**: Core 1 hard-real-time ES8311 audio (`48 kHz`, 64-frame DMA, `~1.33 ms` latency), ESP-DSP PIE 128-bit SIMD synthesis & FX, unified physical hardware + Web UI controls, class-compliant USB-MIDI 1.0 host, native **7" Waveshare DSI Touch LCD (`1280 × 720`)** + Browser Virtual Display, and multi-slot OTA.
- **Layer 2 Universal M-VAVE FM-1 Compatibility (`sdk/layer2-fm1`)**: Zero-modification cross-compilation via `tools/p4-port/p4_port.py` (`felucca-bsp`, `sloop3-hal`, `fm1-open`).
- **ESP32-C6 Companion & Web Portal (`firmware/c6-radio`, `webui/`)**: SoftAP Captive Portal (`P4-1-Synth-Setup`) → STA mDNS (`http://p4-synth.local`), 4-bit SDIO link, live Web UI controls, Virtual Piano, software reboot, and wireless OTA.
- **Hardware & Enclosures**: Full **[Bill of Materials, Wiring Diagrams & Pinouts](./hardware/overview)** plus 3D-printable enclosure models for **P4-One (v1/v2)** and **P4-One Lite** on **[Printables](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35)** and **[MakerWorld](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107)**.

## Verified Live Hardware Matrix

All firmwares below have been compiled with **zero modifications to upstream source repositories** and verified live on the Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) with an **Akai MPK Mini Mk4** connected via USB-A:

| Firmware | Adapter Family | Upstream Repo | Verified Live Status |
| :--- | :--- | :--- | :--- |
| **P4-NOVA (Default)** | Layer 1 Native | `firmware/p4-base` | 8-track / 128-voice groovebox (`VA-Poly`, `FM-4Op`, `Sampler`, `Drums`, `Acid-303`, `Pluck-KS`, `Chord-PD`, `Perc-FM`), SD Tape Recorder, 6-page native `1280×720` HD UI |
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
