# P4-1 Synth — ESP32-C6 Wi-Fi 6 Companion Firmware (`c6-radio`)

The **ESP32-C6 Companion Firmware** runs on the onboard ESP32-C6 co-processor of the **Waveshare ESP32-P4-WIFI6-DEV-KIT**. Every ESP32-P4 synthesizer firmware relies on `c6-radio` to provide wireless networking, Web UI hosting, and OTA/microSD management over the 4-bit SDIO link.

## Key Responsibilities
- **Zero-Install Web Studio (`http://p4-synth.local`)**: Serves the single-file gzipped Web UI (`webui_bundle.html.gz`) over HTTP + WebSockets with live 240×240 virtual display streaming, touch forwarding, virtual piano, and dynamic control surfaces.
- **Captive Portal & mDNS**: Boots into SoftAP (`P4-1-Synth-Setup` at `192.168.4.1`) when unconfigured, then connects to STA Wi-Fi with mDNS (`p4-synth.local`).
- **4-Bit SDIO Bridge**: High-throughput framing between ESP32-C6 and ESP32-P4 for display RLE frames, control events, MIDI, telemetry, and microSD file transfers.
- **Wireless OTA & microSD Synth Launcher**: Exposes `/api/ota/p4`, `/api/ota/c6`, `/api/sd/upload`, `/api/sd/firmwares`, and `/api/sd/boot` for one-click synth switching and updates.
- **UDP OSC Bridge**: Forwards UDP port `9000` OSC packets (`/p4/note/<n>`, `/p4/ctrl/<id>`) to Layer 1 `p4_net_midi_parse_osc()`.

## Build & Flash

```bash
# Build Web UI + C6 firmware and flash over USB/SDIO
python3 scripts/build.py c6
python3 scripts/build.py flash-c6 --port /dev/ttyACM0

# Or wireless OTA update to a running board
python3 scripts/build.py ota-c6 --host p4-synth.local
```

## Documentation
- **[Transport, SDIO Link & Web UI Architecture](https://narioinc.github.io/p4-synth/transport-and-webui)**
- **[Web API & microSD Firmware Endpoints](https://narioinc.github.io/p4-synth/web-api/sdcard-firmwares)**
- **[Building & Flashing Guide](https://narioinc.github.io/p4-synth/building)**
