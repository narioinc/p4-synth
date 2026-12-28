---
id: build-and-ota
title: Building Sample Synths & Pushing OTA Updates
sidebar_label: Build & Push OTA Updates
---

# Building Sample Synths & Pushing Updates

Every sample synth in `examples/` (`p4-mars8`, `p4-orion`, `p4-disciple5`, `p4-hera106`, `p4-patch26`, `p4-fm8`, `p4-granular`, `p4-groovebox`, `p4-studio`, `p4-chop`) links against **Layer 1 SDK** and automatically includes the **12-second auto-rollback OTA safety net**, **`p4_diag` live USB telemetry**, and the themed **Global Settings (`SET`)** screen.

---

## 1. Building Any Sample Synth Locally

Activate ESP-IDF (`v6.1+`) and build any example for `esp32p4`:

```bash
source ~/.espressif/tools/activate_idf_v6.1.1.sh

# Example: build P4-PATCH26 Semi-Modular
cd examples/p4-patch26
idf.py -DIDF_TARGET=esp32p4 build
```

The compiled firmware binary is written to `examples/<name>/build/<project>.bin`.

### Building All Sample Synths at Once
```bash
for dir in examples/p4-*; do
  [ -f "$dir/CMakeLists.txt" ] || continue
  (cd "$dir" && idf.py -DIDF_TARGET=esp32p4 build)
done
```

---

## 2. Pushing a Synth to an In-Flash OTA Slot (Wireless OTA)

P4-1 Synth has **3 dedicated 3 MB in-flash OTA slots** (`ota_0`, `ota_1`, `ota_2`). You can force-push any built `.bin` over Wi-Fi directly to a specific slot without USB:

```bash
# Push P4-PATCH26 into ota_1 (slot 1) and reboot into it
curl -f -H "Expect:" \
  --data-binary @examples/p4-patch26/build/p4_patch26.bin \
  "http://p4-synth.local/api/ota/p4?slot=1"

# Push P4-Studio into ota_2 (slot 2)
curl -f -H "Expect:" \
  --data-binary @examples/p4-studio/build/p4_studio.bin \
  "http://p4-synth.local/api/ota/p4?slot=2"
```

### Switching Active OTA Slots Over Wi-Fi
```bash
# Switch immediately to ota_0 (0), ota_1 (1), or ota_2 (2)
curl -X POST -H "Content-Type: application/json" \
  -d '{"slot":0}' http://p4-synth.local/api/slots/switch
```

---

## 3. Uploading & Booting via microSD Card (`/sdcard/firmwares/`)

To keep unlimited synths on your microSD card without overwriting `ota_0..ota_2`:

```bash
# 1. Upload .bin to /sdcard/firmwares/ (rate-limited for reliable C6 SDIO flushing)
curl -f --limit-rate 80k -H "Expect:" \
  --data-binary @examples/p4-mars8/build/p4_mars8.bin \
  "http://p4-synth.local/api/sd/upload?file=p4_mars8.bin"

# 2. Boot it immediately (stages into hidden sd_slot_a / sd_slot_b)
curl -X POST -H "Content-Type: application/json" \
  -d '{"file":"p4_mars8.bin"}' http://p4-synth.local/api/sd/boot
```

---

## 4. Force-Flashing Over USB (When Wi-Fi Is Offline or Recovering)

Use **`p4-tools`** (no ESP-IDF needed) or `esptool` to write directly to any slot over USB:

```bash
# Force-flash ota_1 (0x320000) via p4-tools CLI
p4-tools flash /dev/ttyACM1 examples/p4-patch26/build/p4_patch26.bin --slot ota_1

# Force-flash ota_2 (0x620000) via p4-tools CLI
p4-tools flash /dev/ttyACM1 examples/p4-studio/build/p4_studio.bin --slot ota_2

# Force-flash primary base firmware (P4-NOVA) to ota_0
python3 scripts/build.py flash-p4 --port /dev/ttyACM1

# Push updated WebUI + ESP32-C6 radio firmware over Wi-Fi
python3 scripts/build.py ota-c6
```

> **12-Second Rollback Safety Net**: Every newly booted OTA or microSD firmware enters a 12-second health gate (`ESP_OTA_IMG_PENDING_VERIFY`). If it crashes or panics during boot, the ESP-IDF bootloader automatically reverts to the last working firmware slot.
