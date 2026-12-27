---
sidebar_position: 12
title: Multi-Slot Launcher & OTA (p4_ota.h)
---

# Multi-Slot Synth Launcher & Wireless P4 OTA (`p4_ota.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_ota.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_ota.h)  
**Source**: [`sdk/layer1/system/p4_ota.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/system/p4_ota.c)

`p4_ota.h` divides the Waveshare ESP32-P4's **16 MB SPI Flash** into **3 independent 3 MB OTA synth slots** (`ota_0`, `ota_1`, `ota_2`) plus `presets` (4 MB) and `fm1_stor` (1 MB) — enabling instant browser switching between **P4-NOVA**, **Skiff v2.8**, and **P4-Granular** (or **P4-FM8**) and wireless `.bin` flashing over Wi-Fi → C6 → 4-bit SDIO.

---

## Function-Level API Reference

### `p4_ota_list_slots()`
```c
size_t p4_ota_list_slots(p4_ota_slot_info_t *out_slots, size_t max_slots);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `out_slots` | `p4_ota_slot_info_t *` | Destination array populated by inspecting each `ota_0..ota_2` partition header (`esp_ota_get_partition_description()` verified against `ESP_APP_DESC_MAGIC_WORD = 0xABCD5432`). |
| `max_slots` | `size_t` (`1..3`) | Maximum entries to write into `out_slots`. |

- **Returns**: Number of OTA app partitions discovered in the partition table (`0..3`).

### `p4_ota_serialize_slots_json()`
```c
size_t p4_ota_serialize_slots_json(char *out_buf, size_t out_size);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `out_buf` / `out_size` | `char *`, `size_t` (`>= 32`, typically `512`) | Writes compact JSON `{"slots":[{"idx":0,"label":"ota_0","name":"...","ver":"...","valid":true,"running":true},...]}` transmitted over SDIO (`0x0B`) to serve `GET /api/slots` on ESP32-C6. |

### `p4_ota_switch_slot()`
```c
esp_err_t p4_ota_switch_slot(uint8_t slot_idx);
```

| Parameter | Type & Range | Logical / Safety Need |
| :--- | :--- | :--- |
| `slot_idx` | `uint8_t` (`0..2`) | Target OTA slot (`ota_0`, `ota_1`, or `ota_2`). Validates `ESP_APP_DESC_MAGIC_WORD` before calling `esp_ota_set_boot_partition()` so switching to an empty/corrupt slot is rejected (`ESP_ERR_INVALID_STATE`) rather than bricking boot. Calls `esp_restart()` after 150 ms. |

### Streaming Wireless OTA (`p4_ota_begin`, `p4_ota_write`, `p4_ota_end`, `p4_ota_abort`, `p4_ota_is_active`)
```c
esp_err_t p4_ota_begin(uint8_t slot_idx, uint32_t total_size);
esp_err_t p4_ota_write(const void *data, size_t len);
esp_err_t p4_ota_end(bool set_boot_and_reboot);
void      p4_ota_abort(void);
bool      p4_ota_is_active(void);
```

| Parameter | Type & Range | Logical / Flash Safety Need |
| :--- | :--- | :--- |
| `slot_idx` | `uint8_t` (`0..2`) | Target partition to erase and flash. If `slot_idx` equals the currently executing XIP partition, `p4_ota_begin()` automatically redirects to `esp_ota_get_next_update_partition()` so running code is never overwritten mid-flight. |
| `total_size` | `uint32_t` (`0` or exact `.bin` bytes) | Passed to `esp_ota_begin()` to pre-erase the exact sector range (or sequential erase when `0`). |
| `data`, `len` | `const void *`, `size_t` (up to `2048` bytes/chunk) | Sequential binary firmware chunk written to SPI Flash; acknowledged per-chunk via `P4_LINK_MSG_P4_OTA_ACK` (`0x0E`) so C6 never overruns flash program latency. |
| `set_boot_and_reboot` | `bool` | After `esp_ota_end()` verifies the image checksum/header, `true` activates the newly flashed slot and reboots ESP32-P4; `false` leaves the current synth running while making the new slot immediately bootable in the Web UI Launcher. |

### `p4_ota_reboot()`
```c
void p4_ota_reboot(void);
```
Performs a clean software reset: turns off the 7" DSI backlight, asserts the ILI9881C hardware reset pulse (`p4_display_prepare_reboot()`), waits for flush completion, and invokes `esp_restart()` so soft reboots never hang on a blue screen.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_ota_list_slots()` / `serialize_slots_json()` | **Core 0 only** (SPI Flash read) | Reads partition headers from XIP Flash (`1–5 ms`); never call from Core 1. | Call once at boot (or when entering the `SET` page) and cache the `p4_ota_slot_info_t[3]` array rather than polling every UI frame. |
| `p4_ota_begin()` / `write()` / `end()` | **Core 0 only** (SPI Flash erase/program) | Erasing/writing SPI Flash temporarily pauses XIP cache access across the chip (`20–80 ms` per sector)! Audio playback will glitch during active wireless flashing. | Mute or stop `p4_audio_stop()` / `p4_sd_tape_stop()` while `p4_ota_is_active()` is `true`; keep firmware `.bin` size comfortably under the `3 MB` (`0x300000`) slot limit. |
| `p4_ota_switch_slot()` / `p4_ota_reboot()` | **Core 0 only** | Calling raw `esp_restart()` instead of `p4_ota_reboot()` leaves the 7" DSI panel initialized and can cause a blue-screen lockup on warm boot. | Always call `p4_ota_reboot()` (or `p4_ota_switch_slot()`) and stop any active SD tape recording first so WAV headers aren't left unpatched. |
