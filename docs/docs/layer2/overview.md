---
sidebar_position: 1
title: Layer 2 Overview
---

# Layer 2 — Universal M-VAVE FM-1 Porting Layer

**Layer 2 (`sdk/layer2-fm1`)** is a zero-modification compatibility layer that cross-compiles unmodified community **M-VAVE FM-1** (JieLi AC7016N) synthesizer firmwares directly to the **400 MHz dual-core ESP32-P4**.

Instead of rewriting upstream synths, `tools/p4-port/p4_port.py` detects which FM-1 HAL family an upstream repository uses, generates an out-of-tree ESP-IDF project in `.p4-port-build/projects/<app>`, symlinks the upstream sources unmodified, and compiles them against the matching Layer 2 adapter backed by **Layer 1 (`sdk/layer1`)**.

---

## Porting Flow

```text
+------------------------------------------------------------------------------+
|  Unmodified Upstream FM-1 Firmware (Git URL or local path)                   |
|  SLOOP 1  |  SLOOP 3  |  JIANT FM v10.9.28  |  Skiff v2.8  |  fm1_open       |
+--------------------------------------+---------------------------------------+
                                       |  Compiled unmodified via p4_port.py
                                       v
+------------------------------------------------------------------------------+
|  HAL Family Adapter (sdk/layer2-fm1/adapters/)                               |
|  • felucca-bsp/  (Pure-C99 fm1_*.h headers + felucca_bsp_p4.c)               |
|  • sloop3-hal/   (SLOOP 3 hal/fm1/ shim + p4_sloop3_compat.h)                |
|  • fm1-open/     (M-VAVE official fm1_engine_control.h bridge)               |
+--------------------------------------+---------------------------------------+
                                       |
                                       v
+------------------------------------------------------------------------------+
|  Shared Virtual FM-1 Hardware Core (sdk/layer2-fm1/core/fm1_virt.c)          |
|  • 44.1 kHz -> 48 kHz Linear Resampling Ring Buffer -> Core 1 ES8311 DMA     |
|  • 240x240 RGB565 Tile Blitter -> Layer 1 Virtual Display (PackBits RLE)     |
|  • 14 Buttons + 7 Encoders + 16 Keys + 14 LEDs -> Layer 1 Control Surface    |
|  • 1 MB Persistent SPI Flash (fm1_stor) + PSRAM XIP Mirror                   |
|  • USB-MIDI 1.0 Host (Akai MPK Mini Mk4) -> FM-1 32-bit USB-MIDI packets     |
+--------------------------------------+---------------------------------------+
                                       |
                                       v
+------------------------------------------------------------------------------+
|  Layer 1 Native SDK (sdk/layer1) + ESP32-C6 Web UI (http://p4-synth.local)   |
+------------------------------------------------------------------------------+
```

---

## 3-Tier Porting Hierarchy & Supported Adapter Families

`p4-port` automatically selects the highest-performance porting level available for a repository, clearly prints which level is being used, and only falls back to **Level 3 (WAMR)** with your explicit consent (interactive `[y/N]` prompt or `--allow-wasm`):

| Porting Level | Adapter | Auto-Detection Signature | Verified Upstream Firmwares | Performance & Behavior |
| :--- | :--- | :--- | :--- | :--- |
| **Level 2 (Portable Host)** | **`fm1-base`** | `app/fm1.toml` | Portable FM-1 TOML apps | Native RISC-V C/C++, cleanest host boundary |
| **Level 2 (Portable Host)** | **`sloop3-hal`** | `hal/fm1/board.h`, `fw/main.c` | **SLOOP 3** (`isod89/sloop3-fm1`) | Native RISC-V C/C++ via `hal/fm1/` host shim ([docs](./adapters-sloop3-open)) |
| **Level 1 (BSP Shim)** | **`felucca-bsp`** | `firmware/src/felucca.c`, `firmware/hal/fm1_lcd_hw.h` | **SLOOP 1**, **JIANT FM v10.9.28**, **Skiff v2.8** | Native RISC-V C99 via 21 pure-C99 `fm1_*.h` BSP shims ([docs](./adapters-felucca)) |
| **Level 1 (BSP Shim)** | **`fm1-open`** | `sdk/include/fm1_engine_control.h`, `app/board` | **M-VAVE `fm1_open`** | Native RISC-V C/C++ via `fm1_engine_control.h` bridge ([docs](./adapters-sloop3-open)) |
| **Level 3 (WAMR AOT Catch-All)** | **`wasm-vibe`** | `.wasm` / `.aot` file or Firmware Hub fallback | Universal WebAssembly FM-1 builds | Flash-XIP WAMR AOT runtime (`vibe_wasm_p4.c`); opt-in prompt when Level 1/2 are unavailable |

---

## Key Zero-Modification Guarantees

1. **Pure-C99 Header Isolation**: `felucca-bsp/include/fm1_*.h` contains zero ESP-IDF or FreeRTOS `#include`s, preventing macro collisions (`HZ`, `BIT`, `MIN`, `MAX`) with bare-metal JieLi C code.
2. **Dynamic Asset Generation**: `p4_port.py` dynamically imports and runs upstream `tools/build.py:generate()` out-of-tree into `.p4-port-build/projects/<app>/gen/` without touching the upstream working tree.
3. **Automatic Linker Fragment (`.lf`) Synthesis**: Custom JieLi ELF sections (`.ram_hot`, `tw_xt`, `.pool`, `.ramx`, `.lowram`, `.lowbss`, etc.) are discovered automatically via regex scan and routed to `flash_text` (code) or `extern_ram` (32 MB PSRAM BSS), keeping internal DMA SRAM wide open for USB-MIDI and 4-bit SDIO.
4. **Persistent Storage (`fm1_stor`)**: All flash erases and writes persist across reboots in a dedicated **1 MB SPI Flash partition** (`fm1_stor`) mirrored in PSRAM for zero-wait XIP reads.

---

## Subpages in This Section

- **[Shared Virtual Hardware Core (`fm1_virt.h`)](./fm1-virt-api)** — Function-level reference for the audio resampler, panel/LED mapper, LCD blitter, USB-MIDI bridge, and persistent flash mirror.
- **[Felucca BSP Adapter (`felucca-bsp`)](./adapters-felucca)** — Complete inventory of all 21 pure-C99 `fm1_*.h` headers powering SLOOP 1, JIANT FM, and Skiff v2.8.
- **[SLOOP 3 & FM-1 Open Adapters](./adapters-sloop3-open)** — Function-level reference for `sloop3-hal` (`hal/fm1/`) and `fm1-open` (`fm1_engine_control.h`).
- **[`p4-port` One-Command CLI Reference](./p4-port-cli)** — Full CLI flags, auto-detection pipeline, out-of-tree build layout, and troubleshooting.
