---
id: p4-tools
title: p4-tools Desktop Utility
sidebar_label: p4-tools (Recovery & Flasher)
---

# `p4-tools` — Desktop Recovery, Flashing & Diagnostics

**`p4-tools`** is a lightweight, zero-dependency cross-platform desktop utility (Windows, macOS, Linux) built in **Rust + Tauri v2** using Espressif's pure-Rust `espflash` library. It requires **no Python, no `esptool.py`, and no ESP-IDF** on the user's machine.

Download pre-built installers from **GitHub Releases** (`p4-tools-v*`):
- **Windows**: `.msi` / `-setup.exe`
- **macOS**: Universal `.dmg` (Apple Silicon & Intel)
- **Linux**: `.AppImage` / `.deb`
- **Headless CLI**: `p4-tools-cli` for terminal scripting & CI

---

## 1. Dashboard & Board Health

Connect your P4-1 Synth via USB and click **Scan** in the sidebar. `p4-tools` automatically identifies Waveshare ESP32-P4 (CH343 / native USB-JTAG) and ESP32-C6 ports without resetting a healthy running synth, then queries live telemetry (`P4DIAG?`) over USB serial.

![p4-tools Dashboard & Board Health](/img/p4-tools/p4-tools-dashboard.png)

### What It Shows
- **Compute & Audio KPIs**: Real-time Core 1 DSP CPU load (average & peak), audio sample rate, I2S DMA block size, and XRUN underrun counter.
- **Memory Health**: Free internal HP SRAM (plus low-watermark) and free 32 MB PSRAM.
- **Storage Summary**: NVS entry usage & namespaces, plus microSD card mount status and free GB.
- **Installed Firmware Slots**: Every in-flash OTA slot (`ota_0`, `ota_1`, `ota_2`) with project name, git version, partition size, and `RUNNING` badge.
- **Peripherals Health**: Waveshare 7" MIPI-DSI panel status, ESP32-C6 4-bit SDIO link status, USB-MIDI controller presence, and SD sample/drum counts.

---

## 2. Flash & One-Click Recovery

Use this page to unbrick a P4-1 Synth stuck in a crash loop or corrupt firmware, or to flash new `.bin` images to **ESP32-P4**, **ESP32-C6**, or **both**.

![p4-tools Flash & One-Click Recovery](/img/p4-tools/p4-tools-flash.png)

### Recovering a Stuck Synth
1. Connect the ESP32-P4 USB port and click **Check Crash Loop** to passively inspect serial logs for `Guru Meditation`, `assert failed`, or `task_wdt` panics.
2. Click **Soft Recover → Boot `ota_0`** to erase **only** the 8 KB `otadata` pointer (`0xF000` on P4 / `0x19000` on C6). The ROM bootloader immediately reverts to factory `ota_0` while keeping your presets, `fm1_stor`, and NVS settings untouched.
3. If auto-reset fails on a wedged board, hold **`BOOT`**, tap **`RESET`**, release **`BOOT`**, then click **Soft Recover** or **Flash Selected Firmware**.

### Flashing P4, C6, or Both (with Chip-ID Guard)
1. Pick the **Target Chip** (`ESP32-P4` or `ESP32-C6`), **Target Slot** (`ota_0`, `ota_1`, `ota_2`, `sd_slot_a`), and **Baud Rate** (`460800` default, `115200` for recovery).
2. Click **Browse…** to pick any `.bin` file. `p4-tools` parses `esp_image_header_t` and `esp_app_desc_t` upfront—displaying project name, version, ESP-IDF version, and SHA-256—and **blocks accidental cross-chip flashes** (e.g. flashing a C6 image onto P4).
3. Click **Flash Selected Firmware** to stream with live progress and SHA-256 verification.

---

## 3. Backup & Restore

Read partitions directly from SPI Flash via the ROM stub—even if the installed firmware cannot boot—and package them into a compressed **`.p4bak`** ZIP archive with per-partition SHA-256 checksums in `manifest.json`.

![p4-tools Backup & Restore](/img/p4-tools/p4-tools-backup.png)

### Backup Modes
- **Quick Backup (~6.1 MB)**: Backs up `ota_0`, `nvs`, `otadata`, `presets` (2 MB SPIFFS), and `fm1_stor` (1 MB Layer 2 virtual NOR flash).
- **Full Raw Flash Image (16 MB P4 / 8 MB C6)**: Bit-for-bit dump of the entire SPI flash chip including bootloader, partition table, and all OTA/SD slots for complete disaster recovery.

---

## 4. Storage & Partition Map

Inspect the full visual flash layout for both **ESP32-P4 (16 MB)** and **ESP32-C6 (8 MB)**, plus live or offline NVS entry usage and RAM budget.

![p4-tools Storage & Partition Map](/img/p4-tools/p4-tools-storage.png)

### Key Capabilities
- **Visual Flash Map**: Proportional partition bar and exact hex offset/size table for `nvs`, `otadata`, `ota_0..ota_2`, `presets`, `fm1_stor`, and hidden `sd_slot_a` / `sd_slot_b`.
- **Offline NVS Inspector**: Click **Read Offline** to dump `nvs` (`0x9000`) directly via the ROM bootloader and parse active/empty pages, used/free entries, and namespaces in pure Rust—even when no firmware is running.
- **RAM & Compute Budget**: Live internal HP SRAM, minimum-free watermark, 32 MB PSRAM usage, and Core 1 DSP load.

---

## 5. microSD Card Browser

Browse the contents of the P4-1 Synth's FAT32 microSD card directly over USB without removing the card from the enclosure.

![p4-tools microSD Card Browser](/img/p4-tools/p4-tools-sdcard.png)

### How to Use
- Use the quick-jump buttons (**`Root /`**, **`/firmwares`**, **`/samples`**) or click any folder row to drill down (`↑ Up` navigates back).
- Check free capacity and file sizes across `/firmwares` (`.bin` synths), `/samples` (`.wav`), `/drums`, `/patches`, and `/recordings`.

---

## 6. Live Serial Monitor & Crash Decoder

Built-in 115200-baud UART console with real-time filtering and automatic severity highlighting.

![p4-tools Live Serial Monitor](/img/p4-tools/p4-tools-monitor.png)

### How to Use
1. Click **Start Monitor** to stream live ESP-IDF logs (`I`, `W`, `E` color-coded).
2. `Guru Meditation`, `assert failed`, `Backtrace:`, and `task_wdt` lines are automatically highlighted in red for instant crash triage.
3. Use the **Filter logs…** input to narrow by tag (e.g. `p4_ota`, `p4_audio`, `p4_sdio_link`), or click **Copy Report** to copy the log buffer to your clipboard.

---

## Headless CLI (`p4-tools`)

Every capability is also exposed via the standalone `p4-tools` CLI binary:

```bash
# Detect connected P4-1 Synth USB ports
p4-tools detect

# Inspect any local .bin firmware (chip ID, app name, version, SHA-256)
p4-tools inspect-bin dist/p4-synth-esp32p4.bin

# Query live board health & compute telemetry (JSON)
p4-tools diag /dev/ttyACM1

# Browse microSD card contents over USB
p4-tools sd-ls /dev/ttyACM1 /firmwares

# Soft-recover a stuck board (erase otadata -> revert to ota_0, keeps presets)
p4-tools recover /dev/ttyACM1

# Flash a firmware to ota_0 (with automatic chip-ID safety check)
p4-tools flash /dev/ttyACM1 dist/p4-synth-esp32p4.bin --slot ota_0

# Create a SHA-256 verified .p4bak backup archive
p4-tools backup /dev/ttyACM1 p4_backup.p4bak
```
