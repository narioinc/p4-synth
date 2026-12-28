---
id: backup-restore
title: Backup & Restore
sidebar_label: Backup & Restore
---

# Backup & Restore

**Backup & Restore** reads SPI flash partitions directly through the ESP32 ROM stub and writes a compressed **`.p4bak`** ZIP archive containing every `.bin` dump plus a SHA-256 `manifest.json`. Because it uses the ROM stub, backups work **even if the installed synth firmware will not boot**.

![p4-tools Backup & Restore](/img/p4-tools/p4-tools-backup.png)

## Backup Modes

| Mode | Partitions Included | Typical Size | Best For |
| :--- | :--- | :---: | :--- |
| **Quick Backup** | `nvs`, `otadata`, `ota_0`, `presets` (2 MB), `fm1_stor` (1 MB) | ~6.1 MB raw (~1.5 MB zipped) | Regular preset, calibration & primary synth backups |
| **Full Raw Flash Image** | Entire `0x000000` → `0x1000000` (16 MB P4) or `0x800000` (8 MB C6) | 16 MB / 8 MB | Complete bit-for-bit disaster recovery |

## How to Create a Backup
1. Choose **Quick Backup** or **Full Raw Flash Image**.
2. Click **Save Backup Archive…** and pick a destination filename (e.g. `p4_backup_2026-12-28.p4bak`).
3. Once complete, the right-hand **Last Backup Manifest** panel lists the board MAC address, timestamp, exact partition offsets, sizes, and SHA-256 digests.

## Restoring from a `.p4bak` Archive
Unzip the `.p4bak` archive and flash any individual partition (e.g. `ota_0.bin`, `presets.bin`, `nvs.bin`) via **Flash & Recover** or the CLI (`p4-tools flash /dev/ttyACM1 ota_0.bin --slot ota_0`).
