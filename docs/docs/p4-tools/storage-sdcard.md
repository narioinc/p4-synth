---
id: storage-sdcard
title: Storage, Partitions & microSD Browser
sidebar_label: Storage & microSD
---

# Storage, Partition Map & microSD Card Browser

## Flash Partition Map & Offline NVS Inspector

Switch between **ESP32-P4 (16 MB)** and **ESP32-C6 (8 MB)** to inspect exact partition offsets, sizes, and roles (`nvs`, `otadata`, `ota_0..ota_2`, `presets`, `fm1_stor`, `sd_slot_a`, `sd_slot_b`, and C6 `webui`).

![p4-tools Storage & Partition Map](/img/p4-tools/p4-tools-storage.png)

- **Offline NVS Reader**: Click **Read Offline** to dump raw NVS (`0x9000`) via the ROM stub and parse active/full/empty pages, used/free entries, and namespace names in pure Rust—even when no firmware is running.
- **RAM & Compute Budget**: Shows live internal HP SRAM free/low-watermark, 32 MB PSRAM headroom, and Core 1 DSP load.

---

## microSD Card Browser

Browse every folder and file inside the P4-1 Synth's FAT32 microSD card directly over USB without ejecting the card.

![p4-tools microSD Card Browser](/img/p4-tools/p4-tools-sdcard.png)

- **Quick Jumps**: Jump directly to **`Root /`**, **`/firmwares`**, or **`/samples`**, or click any folder row to drill down (`↑ Up` returns to parent).
- **Capacity Bar**: Displays live FAT32 free GB, total GB, and percentage used.
- **File Badges**: Highlights `.bin` synth firmwares (`FIRMWARE`), folders (`FOLDER`), and `.wav` samples/recordings with exact file sizes.
