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

## microSD Card Firmware Loader (Hidden `sd_slot` / `ota_3`)

**Source**: [`sdk/layer1/system/p4_ota_sd.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/system/p4_ota_sd.c)

Alongside the 3 independent in-flash OTA slots (`ota_0`..`ota_2`), the 16 MB partition table includes a dedicated hidden 4th app partition (`sd_slot`, subtype `ota_3`, `1.875 MB` at `0xE20000`) carved out of previously unallocated flash. Dropping any compiled ESP32-P4 synth `.bin` into `/sdcard/firmwares/` lets users browse and boot unlimited synths **without ever ejecting or overwriting `ota_0`, `ota_1`, or `ota_2`**.

### Zero-Code Integration for Any Layer 1 Synth
Every synth built on Layer 1 SDK gets microSD firmware loading **automatically with zero extra application code**:
1. `p4synth_init()` non-fatally mounts microSD Slot 0 (`p4_sd_init()`) and runs `p4_ota_init()`, which automatically handles the early-boot **NVS trampoline** when switching directly from one SD firmware to another.
2. `p4_sdio_link_start()` automatically answers Web UI requests (`GET /api/sd/firmwares` and `POST /api/sd/boot`), so the browser **Synths** modal can scan `/sdcard/firmwares/` and load/boot any `.bin` regardless of which synth is currently running.

### SD Firmware API (`p4_ota_sd_*`)
```c
bool      p4_ota_sd_has_hidden_slot(void);
size_t    p4_ota_sd_list(p4_ota_sd_entry_t *out_entries, size_t max_entries);
size_t    p4_ota_sd_serialize_json(char *out_buf, size_t out_size);
esp_err_t p4_ota_sd_boot(const char *filename, p4_ota_sd_progress_cb_t progress_cb, void *ctx);
```

- **Fast 288-Byte Scan**: `p4_ota_sd_list()` reads only `esp_image_header_t` + `esp_app_desc_t` from each `.bin` (`< 2 ms` per file), rejecting non-ESP32-P4 binaries (such as `c6_radio.bin`) or oversized files (`> 1.875 MB`).
- **Zero-Wear SHA-256 Cache Hit**: If the chosen `.bin`'s `app_elf_sha256` already matches `ota_0..ota_2` or `sd_slot`, `p4_ota_sd_boot()` switches instantly (~1 s, **0 flash writes**).
- **Protected `sd_slot` + NVS Trampoline**: Cache misses stream at ~250–400 KB/s (~1.5–2 s for a 560 KB synth) into `sd_slot`. If already executing from `sd_slot`, the loader stores the target filename in NVS, hops briefly via `ota_0` where early `p4_ota_init()` completes the flash into `sd_slot` before audio/UI starts, and reboots into the new synth.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_ota_list_slots()` / `serialize_slots_json()` | **Core 0 only** (SPI Flash read) | Reads partition headers from XIP Flash (`1–5 ms`); never call from Core 1. | Call once at boot (or when entering the `SET` page) and cache the `p4_ota_slot_info_t[3]` array rather than polling every UI frame. |
| `p4_ota_sd_list()` / `p4_ota_sd_boot()` | **Core 0 only** (SDMMC + SPI Flash) | Scans 288 B per `.bin` on FAT32 (`~2 ms`/file); flashing streams 16 KB internal RAM chunks (`~1.5–2 s`) and stops Core 1 audio + SD tape automatically. | Never call from Core 1; pass a lightweight `progress_cb` to update the 7" DSI screen every 64 KB. |
| `p4_ota_begin()` / `write()` / `end()` | **Core 0 only** (SPI Flash erase/program) | Erasing/writing SPI Flash temporarily pauses XIP cache access across the chip (`20–80 ms` per sector)! Audio playback will glitch during active wireless flashing. | Mute or stop `p4_audio_stop()` / `p4_sd_tape_stop()` while `p4_ota_is_active()` is `true`; keep firmware `.bin` size comfortably under the `3 MB` (`0x300000`) slot limit. |
| `p4_ota_switch_slot()` / `p4_ota_reboot()` | **Core 0 only** | Calling raw `esp_restart()` instead of `p4_ota_reboot()` leaves the 7" DSI panel initialized and can cause a blue-screen lockup on warm boot. | Always call `p4_ota_reboot()` (or `p4_ota_switch_slot()`) and stop any active SD tape recording first so WAV headers aren't left unpatched. |
