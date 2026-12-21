---
sidebar_position: 12
title: Multi-Slot Launcher & OTA (p4_ota.h)
---

# Multi-Slot Synth Launcher & Wireless P4 OTA (`p4_ota.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_ota.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_ota.h)  
**Source**: [`sdk/layer1/system/p4_ota.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/system/p4_ota.c)

The Waveshare ESP32-P4-WIFI6-DEV-KIT includes **16 MB SPI Flash**. `p4_ota.h` divides this into **3 independent 3 MB OTA synth slots** (`ota_0`, `ota_1`, `ota_2`) plus a shared 1 MB `fm1_stor` partition — letting you keep **P4-NOVA**, **Skiff v2.8**, and **JIANT FM** (or any custom Layer 1 synth) installed simultaneously and switch between them from `http://p4-synth.local` in 2 seconds without a USB cable.

---

## 16 MB Partition Layout (`firmware/p4-base/partitions.csv`)

| Partition | Subtype | Offset | Size | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| `nvs` | `nvs` | `0x009000` | 24 KB | System NVS |
| `otadata` | `ota` | `0x00F000` | 8 KB | Active boot slot selector |
| `phy_init` | `phy` | `0x011000` | 4 KB | PHY calibration |
| **`ota_0`** | `ota_0` | `0x020000` | **3 MB** | Synth Slot 0 (e.g., *P4-NOVA*) |
| **`ota_1`** | `ota_1` | `0x320000` | **3 MB** | Synth Slot 1 (e.g., *Skiff v2.8*) |
| **`ota_2`** | `ota_2` | `0x620000` | **3 MB** | Synth Slot 2 (e.g., *JIANT FM* / *SLOOP 3*) |
| `presets` | `spiffs` | `0x920000` | 4 MB | Layer 1 internal patch storage |
| `fm1_stor` | `0x99` | `0xD20000` | 1 MB | Persistent FM-1 Layer 2 flash mirror |

---

## Function-Level C API Reference

| Function | Description |
| :--- | :--- |
| `size_t p4_ota_list_slots(p4_ota_slot_info_t *out_slots, size_t max_slots)` | Reads `esp_app_desc_t` from `ota_0..ota_2` and populates `index`, `valid`, `running`, `label`, `app_name`, `version`, and `size_bytes`. |
| `size_t p4_ota_serialize_slots_json(char *out_buf, size_t out_size)` | Serializes slot metadata into `{"slots":[...]}` JSON for ESP32-C6 (`GET /api/slots`). |
| `esp_err_t p4_ota_switch_slot(uint8_t slot_idx)` | Verifies `slot_idx` contains a valid ESP32-P4 image, calls `esp_ota_set_boot_partition()`, and reboots into the target synth. |
| `esp_err_t p4_ota_begin(uint8_t slot_idx, uint32_t total_size)` | Begins streaming a wireless firmware update into `slot_idx` (auto-selects next inactive slot if `slot_idx` is currently executing). |
| `esp_err_t p4_ota_write(const void *data, size_t len)` | Writes a streamed firmware chunk to SPI Flash. |
| `esp_err_t p4_ota_end(bool set_boot_and_reboot)` | Validates SHA256/image header and optionally sets the new slot active and reboots. |
| `void p4_ota_abort(void)` | Aborts an in-progress wireless OTA transfer safely. |
| `bool p4_ota_is_active(void)` | Returns `true` while an OTA stream is in progress (`p4_sdio_link` pauses display/telemetry traffic for maximum flash throughput). |

---

## Wireless P4 OTA & Slot Switching over HTTP (`p4-synth.local`)

ESP32-C6 bridges HTTP requests directly to ESP32-P4 over 4-bit SDIO using per-chunk ACK flow control (`P4_LINK_MSG_P4_OTA = 0x0D`, `P4_LINK_MSG_P4_OTA_ACK = 0x0E`):

```bash
# List installed synths across ota_0, ota_1, ota_2
curl http://p4-synth.local/api/slots

# Wirelessly flash Skiff v2.8 into Slot 1 (ota_1) and boot it immediately
curl -X POST --data-binary @dist/p4-skiff.bin "http://p4-synth.local/api/ota/p4?slot=1&boot=1"

# Switch back to P4-NOVA in Slot 0 (ota_0)
curl -X POST -H "Content-Type: application/json" -d '{"slot":0}' http://p4-synth.local/api/slots/switch
```

Or simply click the **Synths** button in the top bar of `http://p4-synth.local` to switch slots or upload a `.bin` file straight from your browser!
