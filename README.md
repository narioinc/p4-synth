# P4-1 Synth

![P4-1 Synth Vector Poster](docs/static/img/p4-synth-poster.svg)

**Ultra-low-latency ESP32-P4 Synthesizer SDK & Universal Zero-Modification M-VAVE FM-1 Compatibility Platform** for the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2)**.

📚 **Full Documentation (GitHub Pages)**: [https://narioinc.github.io/p4-synth/](https://narioinc.github.io/p4-synth/)

## Architecture at a Glance

- **Layer 1 Native SDK (`sdk/layer1`)**: C/C++20 SDK powered by **ESP-DSP** PIE 128-bit SIMD, Core 1 hard-real-time ES8311 audio (`48 kHz`, 64-frame DMA = `1.33 ms`), unified physical hardware + browser Web UI control surface (`knob`, `slider`, `switch`, `button`, `encoder`, `pad`, `led` + firmware LED feedback), class-compliant USB-MIDI 1.0 host (verified with **Akai MPK Mini Mk4**), and pluggable Virtual/Physical Display output (`p4_display`).
- **Layer 2 Universal FM-1 Porting (`sdk/layer2-fm1` + `tools/p4-port/p4_port.py`)**: Cross-compiles **unmodified** M-VAVE FM-1 firmware repositories directly to ESP32-P4 RISC-V with zero upstream edits.
- **ESP32-C6 Companion & Web UI (`firmware/c6-radio` + `webui/`)**: SoftAP provisioning (`P4-1-Synth-Setup`) → STA mDNS (`http://p4-synth.local`), live 240×240 Virtual Display over 4-bit SDIO (PackBits Hybrid RLE, 30 Hz diffing, `TCP_NODELAY`, `WIFI_PS_NONE`, `requestAnimationFrame` canvas), and wireless Wi-Fi OTA (`/api/ota/c6`).

## Live Verified M-VAVE FM-1 Ports (Zero Upstream Edits)

| Firmware | Adapter | Upstream Repo | Verified Live on Rev 1.2 Hardware |
| :--- | :--- | :--- | :--- |
| **JIANT FM v10.9.28** | `felucca-bsp` | `juanjiant-bit/JIANT` | Full 240×240 screen (**31 ms**, 13.5 KB), live audio, 21/21 controls, 0 xruns |
| **SLOOP 1** | `felucca-bsp` | `isod89/sloop-fm1` | Full 240×240 screen (~76 ms, 14.7 KB), live audio, 21/21 controls, 0 xruns |
| **SLOOP 3** | `sloop3-hal` | `isod89/sloop3-fm1` | Full 240×240 screen, live groovebox audio, 21/21 controls + blinking LEDs |
| **FM-1 Open** | `fm1-open` | `m-vave/fm1_open` | Adapter integrated in `p4-port` |

## Quickstart

```bash
# Build P4 base synth, Web UI, C6 radio firmware, and Docusaurus docs
python3 scripts/build.py all

# Flash ESP32-P4 base synth over USB-C
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# Port & flash ANY unmodified M-VAVE FM-1 firmware (e.g., JIANT FM)
python3 tools/p4-port/p4_port.py build https://github.com/juanjiant-bit/JIANT.git --flash /dev/ttyACM0
```
