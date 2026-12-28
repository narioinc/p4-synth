---
id: cli-reference
title: p4-tools CLI Reference & Examples
sidebar_label: CLI Reference & Examples
---

# `p4-tools` Headless CLI Reference

Every desktop capability is available from the standalone `p4-tools` CLI (`tools/p4-tools/target/release/p4-tools`) for scripting, CI, and headless recovery.

## Command Summary

| Command | Arguments / Flags | Description |
| :--- | :--- | :--- |
| `detect` | *(none)* | List connected USB serial ports and flag P4-1 Synth boards |
| `probe` | `<PORT>` | Read chip ID, silicon rev, MAC address & flash size via ROM bootloader |
| `diag` | `<PORT>` | Query live `P4DIAG?` JSON telemetry (DSP CPU, RAM, NVS, SD, OTA slots) |
| `sd-ls` | `<PORT> [PATH]` | Browse any directory inside `/sdcard` over USB (default `/`) |
| `inspect-bin` | `<FILE>` | Parse local `.bin` header (`chip`, `project_name`, `version`, `sha256`) |
| `flash` | `<PORT> <FILE> [--slot ota_0] [--baud 460800]` | Flash `.bin` to a named slot or hex offset (`0x...`) with chip-ID guard |
| `recover` | `<PORT>` | Soft recovery: erase `otadata` only so board boots factory `ota_0` |
| `backup` | `<PORT> <OUT.p4bak> [--full]` | Dump flash partitions into a SHA-256 verified `.p4bak` ZIP archive |
| `monitor` | `<PORT>` | Stream 115200-baud UART0 logs with crash/error classification |

---

## Detailed Examples

### 1. Detect Connected USB Boards
```bash
p4-tools detect
```
Sample output:
```json
[
  {
    "port": "/dev/ttyACM1",
    "vid": 6790,
    "pid": 21971,
    "product": "USB Single Serial",
    "likely_chip": "esp32p4",
    "likely_p4_synth": true,
    "health_hint": "Ready to inspect",
    "appears_stuck": false
  }
]
```

### 2. Inspect a Local `.bin` Before Flashing
```bash
p4-tools inspect-bin dist/p4-synth-esp32p4.bin
```
Sample output:
```json
{
  "valid": true,
  "chip": "esp32p4",
  "chip_id_raw": 18,
  "project_name": "p4_synth_base",
  "version": "p4-tools-v0.1.0",
  "compile_date": "Dec 28 2026",
  "idf_version": "v6.1.1",
  "size_bytes": 744032,
  "sha256": "0cb02e1b3c706acd4d6ddaaedf9c8e1d..."
}
```

### 3. Live Board Health & Storage Diagnostics
```bash
p4-tools diag /dev/ttyACM1
```
Returns JSON with `dsp` (`cpu_pct`, `peak_pct`, `sr`, `block`, `xruns`), `mem` (`sram_free`, `sram_min`, `psram_free`), `nvs` (`used`, `free`, `total`, `namespaces`), `sd` (`mounted`, `total_mb`, `free_mb`), `disp`, and all `slots`.

### 4. Browse microSD Card Contents Over USB
```bash
# List microSD root folders
p4-tools sd-ls /dev/ttyACM1 /

# List installed microSD synth firmwares
p4-tools sd-ls /dev/ttyACM1 /firmwares
```

### 5. Recover a Stuck / Boot-Looping Synth
```bash
# Erases only otadata (0xF000 on P4 / 0x19000 on C6) -> boots ota_0, keeps presets & NVS
p4-tools recover /dev/ttyACM1
```

### 6. Flash ESP32-P4 or ESP32-C6 Firmware
```bash
# Flash primary synth to ota_0 (0x20000)
p4-tools flash /dev/ttyACM1 dist/p4-synth-esp32p4.bin --slot ota_0

# Flash a second synth directly into ota_1 (0x320000)
p4-tools flash /dev/ttyACM1 dist/samples/p4_patch26.bin --slot ota_1

# Flash a third synth directly into ota_2 (0x620000)
p4-tools flash /dev/ttyACM1 dist/samples/p4_studio.bin --slot ota_2

# Flash at an explicit hex offset at safe 115200 baud
p4-tools flash /dev/ttyACM1 dist/p4-synth-esp32c6.bin --slot 0x20000 --baud 115200
```

### 7. Create a SHA-256 Verified Backup Archive
```bash
# Quick backup (nvs, otadata, ota_0, presets, fm1_stor)
p4-tools backup /dev/ttyACM1 my_p4_backup.p4bak

# Full 16 MB P4 / 8 MB C6 bit-for-bit flash image
p4-tools backup /dev/ttyACM1 my_p4_full_16mb.p4bak --full
```

### 8. Live Serial Console Monitor
```bash
p4-tools monitor /dev/ttyACM1
```
