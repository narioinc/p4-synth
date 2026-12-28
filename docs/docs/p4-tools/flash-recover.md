---
id: flash-recover
title: Flash & One-Click Recovery
sidebar_label: Flash & Recovery
---

# Flash & One-Click Recovery

Use **Flash & One-Click Recovery** to unbrick a synth stuck in a boot loop or corrupt firmware, or to flash new `.bin` images to **ESP32-P4**, **ESP32-C6**, or **both**.

![p4-tools Flash & One-Click Recovery](/img/p4-tools/p4-tools-flash.png)

## One-Click Soft Recovery (Unbrick Without Losing Data)
If a newly flashed synth crashes, hangs, or shows a blank screen:
1. Connect the ESP32-P4 USB port and click **Check Crash Loop** to passively inspect serial logs for `Guru Meditation`, `assert failed`, `invalid header`, or `task_wdt` panics.
2. Click **Soft Recover → Boot `ota_0`**.
   - This erases **only** the 8 KB `otadata` pointer (`0xF000` on ESP32-P4 / `0x19000` on ESP32-C6).
   - The ROM bootloader immediately reverts to known-good factory `ota_0` (`P4-NOVA`) while preserving your `nvs` settings, `presets` SPIFFS partition, and `fm1_stor` virtual flash.
3. **Manual Bootloader Fallback**: If auto-reset via DTR/RTS cannot interrupt a wedged board, hold **`BOOT`**, tap **`RESET`**, release **`BOOT`**, then click **Soft Recover** or **Flash Selected Firmware**.

## Flashing ESP32-P4 or ESP32-C6 (Chip-ID Guarded)
1. Select **Target Chip** (`ESP32-P4` 16 MB or `ESP32-C6` 8 MB), **Target Slot** (`ota_0`, `ota_1`, `ota_2`, or `sd_slot_a`), and **Baud Rate** (`460,800` default; `115,200` for noisy cables).
2. Click **Browse…** to select any `.bin` file. `p4-tools` parses `esp_image_header_t` and `esp_app_desc_t` before flashing—displaying project name, version, ESP-IDF version, size, and SHA-256.
3. **Cross-Chip Protection**: If you accidentally pick a C6 `.bin` while connected to ESP32-P4 (or vice versa), `p4-tools` blocks the write before erasing any flash sector.
4. Click **Flash Selected Firmware** and watch the real-time progress bar until SHA-256 verification completes.
