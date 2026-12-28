---
id: overview
title: p4-tools Overview
sidebar_label: Overview & Downloads
---

# `p4-tools` — Cross-Platform Desktop & CLI Utility

**`p4-tools`** is an optimized, zero-dependency **Rust + Tauri v2** desktop application and headless CLI for **P4-1 Synth** (ESP32-P4 + ESP32-C6). Built directly on Espressif's pure-Rust `espflash` library, it requires **no Python, no `esptool.py`, and no ESP-IDF** on the user's computer.

## Key Capabilities

| Feature | What It Does | Works When Board Is Stuck? |
| :--- | :--- | :---: |
| **[Dashboard & Board Health](./dashboard-health)** | Live Core 1 DSP CPU %, XRUNs, SRAM/PSRAM, NVS, microSD & OTA slot status | Partial (via Probe) |
| **[Flash & One-Click Recovery](./flash-recover)** | Unbrick crash-looping synths (`otadata` soft recover) & flash P4/C6 with chip-ID guard | **Yes** |
| **[Backup & Restore](./backup-restore)** | Read-back SPI flash partitions & presets into SHA-256 verified `.p4bak` ZIPs | **Yes** |
| **[Storage, Partitions & microSD](./storage-sdcard)** | Visual 16 MB P4 / 8 MB C6 flash map, offline NVS parser & USB microSD file browser | **Yes** (Flash & NVS) |
| **[Live Serial Monitor](./serial-monitor)** | 115200-baud UART console with automatic crash/panic highlighting & log copy | **Yes** |
| **[Headless CLI](./cli-reference)** | Scriptable terminal binary (`p4-tools`) for every desktop feature | **Yes** |

## Pre-Built Downloads (GitHub Releases)

Download the latest release from **`https://github.com/narioinc/p4-synth/releases`** (`p4-tools-v*`):

- **Windows (x64)**: `p4-tools_*_x64_en-US.msi` or `p4-tools_*_x64-setup.exe`
- **macOS (Apple Silicon + Intel)**: `p4-tools_*_universal.dmg`
- **Linux (x64)**: `p4-tools_*_amd64.AppImage` or `p4-tools_*_amd64.deb`
- **Headless CLI**: `p4-tools-cli-{linux-x64,macos-universal,windows-x64}`

Want to compile from source? See **[Building & Running Locally](./build-and-run)**.
