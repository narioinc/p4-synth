---
sidebar_position: 5
title: Building, Flashing & CI
---

# Building, Flashing & CI

## Prerequisites

1. **ESP-IDF v6.1.1** installed via EIM (default location `~/.espressif/tools/activate_idf_v6.1.1.sh`, or set `IDF_ACTIVATE_SCRIPT`).
2. **Node.js 20+** and `npm` (for building the `webui/` bundle and `docs/` Docusaurus site).
3. **Python packages** in the ESP-IDF venv (needed for out-of-tree FM-1 asset generators in SLOOP 1 and JIANT FM):
   ```bash
   ~/.espressif/tools/python/v6.1.1/venv/bin/pip install Pillow fonttools
   ```

## Unified Build CLI (`scripts/build.py`)

| Command | Action |
| :--- | :--- |
| `python3 scripts/build.py all` | Builds Web UI (`webui/`), ESP32-C6 firmware (`dist/p4-synth-esp32c6.bin`), ESP32-P4 base firmware (`dist/p4-synth-esp32p4.bin`), and Docusaurus docs (`docs/build/`) |
| `python3 scripts/build.py p4` | Builds `firmware/p4-base` only |
| `python3 scripts/build.py webui` | Builds `webui/` and embeds it into `firmware/c6-radio/main/webui_bundle.html` |
| `python3 scripts/build.py c6` | Builds `webui/` + `firmware/c6-radio` |
| `python3 scripts/build.py docs` | Builds the Docusaurus static documentation site |
| `python3 scripts/build.py flash-p4 --port /dev/ttyACM0` | Builds & flashes ESP32-P4 over USB-C |
| `python3 scripts/build.py ota-c6` | Rebuilds Web UI + C6 firmware and flashes C6 wirelessly via `http://p4-synth.local/api/ota/c6` |
| `python3 scripts/build.py set-wifi --port /dev/ttyACM0 --ssid "..." --pass "..."` | Sends Wi-Fi credentials over serial → P4 → SDIO → C6 NVS |
| `python3 scripts/build.py flash-c6-sdio --port /dev/ttyACM0` | Recovery flash of ESP32-C6 from ESP32-P4 over 4-bit SDIO (prompts to short C6 BOOT pins, then restores P4 firmware) |

## Porting & Flashing M-VAVE FM-1 Firmwares (`p4-port`)

```bash
# Port & flash JIANT FM (felucca-bsp)
python3 tools/p4-port/p4_port.py build https://github.com/juanjiant-bit/JIANT.git --flash /dev/ttyACM0

# Port & flash SLOOP 3 (sloop3-hal)
python3 tools/p4-port/p4_port.py build https://github.com/isod89/sloop3-fm1.git --flash /dev/ttyACM0

# Port & flash SLOOP 1 (felucca-bsp)
python3 tools/p4-port/p4_port.py build https://github.com/isod89/sloop-fm1.git --flash /dev/ttyACM0

# Force a specific adapter manually
python3 tools/p4-port/p4_port.py build ./my-fm1-fw --adapter felucca-bsp --flash /dev/ttyACM0
```

## Continuous Integration (`.github/workflows/ci.yml`)

GitHub Actions automatically verifies every push and pull request across three jobs:
1. **Web UI + Docusaurus** (`npm ci && npm run build` in `webui/` and `docs/`)
2. **ESP32-P4 Base Firmware** (`idf.py -DIDF_TARGET=esp32p4 build`)
3. **ESP32-C6 Radio Firmware** (`idf.py -DIDF_TARGET=esp32c6 build`)

## Troubleshooting FAQ

- **`http://p4-synth.local` keeps spinning or doesn't load**: Check `curl http://p4-synth.local/api/status`. If unreachable, check whether the C6 fell back to SoftAP **`P4-1-Synth-Setup`** (`192.168.4.1`) or reprovision via `python3 scripts/build.py set-wifi --port /dev/ttyACM0 --ssid ... --pass ...`.
- **USB-MIDI controller shows `none` in the header**: Verify the yellow jumper is set to **`DEVICE`** and the controller is plugged into the **top USB-A port furthest from the Ethernet jack**.
- **Noise floor on amplified speakers**: Power the ESP32-P4 from an isolated 5 V USB wall adapter or use a 3.5 mm ground-loop isolator (headphones are dead quiet).
- **Running Docusaurus locally with live reload**:
  ```bash
  cd docs && npm start
  ```
