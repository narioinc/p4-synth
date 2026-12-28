---
id: dashboard-health
title: Dashboard & Board Health
sidebar_label: Dashboard & Health
---

# Dashboard & Board Health

The **Dashboard & Board Health** view connects non-disruptively to your P4-1 Synth over USB serial (without triggering an unwanted reset) and displays real-time compute, memory, storage, and peripheral telemetry from Layer 1's mandatory `p4_diag` service.

![p4-tools Dashboard & Board Health](/img/p4-tools/p4-tools-dashboard.png)

## Sidebar Connection Bar
- **Scan**: Auto-discovers connected USB serial ports and highlights Waveshare ESP32-P4 (CH343 `1A86:55D3` / Native USB-JTAG `303A:1001`) and ESP32-C6 devices.
- **Probe Chip**: Connects to the ROM bootloader to verify exact silicon revision, MAC address, crystal frequency, and SPI flash capacity (16 MB P4 / 8 MB C6).
- **Reboot**: Sends `P4REBOOT` for a clean display-blanked software reset.

## Live KPI Cards
1. **Core 1 DSP CPU**: Average and peak real-time audio callback load (%) plus DMA XRUN counter.
2. **Audio Engine**: Active sample rate (`48.0 kHz` / `44.1 kHz`) and I2S DMA block size (`64` frames).
3. **Internal SRAM**: Free internal HP SRAM and minimum-free watermark (critical for DMA/SDIO headroom).
4. **32 MB PSRAM**: Free vs. total external PSRAM.
5. **NVS Storage**: Used/total NVS entries and namespace count.
6. **microSD Card**: FAT32 mount status and free GB out of total card capacity.

## Installed Firmware Slots & Hardware Health
- **Installed Firmware Slots**: Lists `ota_0`, `ota_1`, and `ota_2` with project name, git version, size, and `RUNNING` / `READY` badges.
- **Hardware & Peripherals Health**: Reports Waveshare 7" MIPI-DSI panel resolution (`1280×720`), ESP32-C6 4-bit SDIO link status, USB-MIDI controller connection, and loaded microSD sample/drum counts.
