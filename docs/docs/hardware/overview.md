---
sidebar_position: 1
title: Hardware, BOM & Wiring
---

# P4-One & P4-One Lite — Hardware, BOM & Wiring

Everything needed to source, 3D-print, assemble, and wire both **P4-One** desktop console variants around the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2)** and **Waveshare 7" DSI Touch LCD Type A (`1280 × 720`)**.

:::tip Download the 3D-Printable Enclosure
Grab the ready-to-print STL / 3MF files and print profiles for the **P4-One** enclosure from:
- **[Printables — P4-One Modular Synth](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35)**
- **[MakerWorld — P4-One Synth](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107)**
:::

## Variant Overview

| Feature | **P4-One (v1)** | **P4-One (v2 — Touch)** | **P4-One Lite** |
| :--- | :--- | :--- | :--- |
| **Footprint (`W × H × D`)** | `318 × 165 × 44 mm` (`25°` tilt) | `318 × 165 × 44 mm` (`25°` tilt) | `204 × 165 × 44 mm` (`25°` tilt) |
| **Enclosure Construction** | 2-half interlocking split (`220×220` bed) | 2-half interlocking split (`220×220` bed) | **Single-piece** (`220×220` bed) |
| **7" DSI Touch Display** | `1280 × 720` ILI9881C + GT9271 | `1280 × 720` ILI9881C + GT9271 | `1280 × 720` ILI9881C + GT9271 |
| **EC11 Rotary Encoders** | `10×` (`4` under screen + `6` matrix) | `10×` (`4` under screen + `6` matrix) | `4×` (under screen) |
| **92 mm Slide Faders** | `2×` (`GPIO 22`, `GPIO 23` ADC1) | `2×` (`GPIO 22`, `GPIO 23` ADC1) | — |
| **HTTM Capacitive Buttons** | — | `5×` (`PLAY/PAUSE/REC/MUTE/SHIFT`) | — |
| **MCP23017 I²C Expanders** | `2×` (`0x20`, `0x21`) | `2×` (`0x20`, `0x21`) | `1×` (`0x20`) |
| **Battery & Power** | `835156` 5000 mAh LiPo + `TP4056` + `M19` | `835156` 5000 mAh LiPo + `TP4056` + `M19` | `835156` 5000 mAh LiPo + `TP4056` + `M19` |
| **Enclosure STLs & `.FCStd`** | `enclosure/output/p4-one/` | `enclosure/output/p4-one/` | `enclosure/output/p4-one-lite/` |

## Documentation Pages

- **[Bill of Materials (BOM)](./bom)** — Complete parts list, unified `M2.5` screw / hex nut / brass heat-set insert schedules, 3D-printed STL checklists, and consumables for **P4-One (v1/v2)** and **P4-One Lite**.
- **[P4-One (v1 & v2) Wiring & Pinouts](./wiring-p4-one)** — Power tree, `2× MCP23017` (`0x20`/`0x21`) bus diagram, `10× EC11` + `2× Slide Fader` + `5× HTTM` pinouts, and conflict-free Waveshare GPIO map.
- **[P4-One Lite Wiring & Pinouts](./wiring-p4-one-lite)** — Compact power tree, single `MCP23017` (`0x20`) diagram, `4× EC11` pinout (`PA0..PA7` + `PB0..PB3` + 4 spare GPIOs), and conflict-free Waveshare GPIO map.
- **[Modular PCB Kit Overview](./pcb-overview)** — 5-board DIY hand-solderable PCB kit (`p4_power_bms`, `p4_waveshare_hat`, `p4_ctrl_left`, `p4_enc_bot`, `p4_fader_dual`) with 3D renders and zero-case-modification fit.
- **[PCB BOM & Cables](./pcb-bom)** — Consolidated SMD, THT, and FFC/JST cable shopping list across all 5 PCBs.
- **[Connector Reference & Interconnects](./pcb-connectors)** — Every connector's purpose, exact pinout, and board-to-board cable pairing.
