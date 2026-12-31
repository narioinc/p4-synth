---
sidebar_position: 2
title: Bill of Materials (BOM)
---

# Complete Bill of Materials — P4-One & P4-One Lite

This page lists every electronic module, mechanical fastener (screws, brass heat-set inserts, hex nuts), 3D-printed enclosure part, and wiring consumable needed to build either the flagship **P4-One** (v1 or v2 with HTTM touch buttons) or the compact single-piece **P4-One Lite**.

---

## 1. Quick Model Comparison

| Feature | **P4-One (v1)** | **P4-One (v2 — Touch)** | **P4-One Lite** |
| :--- | :--- | :--- | :--- |
| **Enclosure Size (`W × H × D`)** | `318 × 165 × 44 mm` (`25°` tilt) | `318 × 165 × 44 mm` (`25°` tilt) | `204 × 165 × 44 mm` (`25°` tilt) |
| **Print Bed Requirement** | `220 × 220 mm` (2-half split) | `220 × 220 mm` (2-half split) | `220 × 220 mm` (**single-piece**) |
| **7" DSI Touch Display** | Yes (`1280 × 720`) | Yes (`1280 × 720`) | Yes (`1280 × 720`) |
| **EC11 Rotary Encoders** | `10×` (`4` under screen + `6` matrix) | `10×` (`4` under screen + `6` matrix) | `4×` (under screen) |
| **92 mm Slide Faders** | `2×` | `2×` | — |
| **HTTM Capacitive Touch Buttons** | — | `5×` (`PLAY/PAUSE/REC/MUTE/SHIFT`) | — |
| **MCP23017 I2C Expanders** | `2×` (`0x20`, `0x21`) | `2×` (`0x20`, `0x21`) | `1×` (`0x20`) |
| **STL & FreeCAD Folder** | `enclosure/output/p4-one/` | `enclosure/output/p4-one/` | `enclosure/output/p4-one-lite/` |

---

## 2. Core Electronics (Shared + Model-Specific)

| Component | Spec / Model | P4-One (v1) | P4-One (v2) | P4-One Lite | Notes |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **Main Compute Board** | Waveshare `ESP32-P4-WIFI6-DEV-KIT` | `1` | `1` | `1` | 400 MHz dual-core RISC-V + 32 MB PSRAM + onboard ESP32-C6 + ES8311 DAC |
| **Touchscreen Display** | Waveshare 7" DSI Touch LCD Type A (`1280×720`, ILI9881C + GT9271) | `1` | `1` | `1` | Includes 15-pin MIPI-DSI FPC ribbon cable & 4 rear M2.5 standoffs |
| **Rotary Encoders** | `EC11` switched rotary encoder (`15–20 mm` D-shaft, `M7` bushing + nut) | `10` | `10` | `4` | Includes panel nut & washer; add `6 mm` D-shaft synth knobs |
| **Slide Potentiometers** | `92 mm` linear `10 kΩ` slide fader PCB module (`85 × 15 mm` hole pitch) | `2` | `2` | `0` | Add `2×` fader caps |
| **Capacitive Touch Buttons** | `HTTM` backlit capacitive touch button module (`16.6 × 16.6 mm`) | `0` | `5` | `0` | For `PLAY`, `PAUSE`, `REC`, `MUTE`, `SHIFT` (v2 front bezel only) |
| **I2C GPIO Expander** | DFRobot Gravity `MCP23017` (`DFR0626`, `44 × 32 mm`) | `2` | `2` | `1` | Set DIP addresses to `0x20` (and `0x21` on full P4-One) |
| **LiPo Battery** | `3.7 V` `835156` `5000 mAh` LiPo cell (`56 × 51 × 8.3 mm` + PCM) | `1` | `1` | `1` | Fits smooth puncture-free `64 × 53 mm` battery bay |
| **LiPo Charger** | `TP4056` USB-C `1 A` charger module with protection (`28 × 17.5 mm`) | `1` | `1` | `1` | Drops into 6-DOF cradle on Left Wall with dual LED pinholes; clamped with screwed TP4056 bridge retainer |
| **USB Back-Feed Blocking Diode** | Vishay `SB540` (`40 V`, `5 A`, DO-201AD axial Schottky rectifier) | `1` | `1` | `1` | Inline between 5V Boost / M19 and Waveshare `5V` pin (cathode band toward Waveshare) — protects battery/boost when PC USB programming cable is connected |
| **Power Switch** | `M19` latching metal push button (`Ø19 mm` panel mount + nut) | `1` | `1` | `1` | Mounts on Top-Rear Wall next to LiPo & SMA |
| **Wi-Fi Antenna + Pigtail** | Bulkhead `SMA-Female` (`1/4"-36`, `5.5 mm` D-flat) to `U.FL/IPEX` pigtail + `2.4 GHz` whip | `1` | `1` | `1` | Mounts on Top-Rear Wall with anti-rotation D-flat |
| **microSD Card** | FAT32 microSD (`8–32 GB`, Class 10 / U1) | `1` | `1` | `1` | For Direct-to-SD WAV recording, samples, and 8 project slots |
| **Speaker (Optional)** | `8 Ω 2 W` mini speaker (`JST-PH 2-pin`) | `1` | `1` | `1` | Connects to onboard NS4150B speaker amplifier; vents through rear grille |

---

## 3. Fasteners, Screws, Heat-Set Inserts & Nuts

Both enclosures standardize on **`M2.5`** hardware throughout so you only need one hex key (`2.0 mm` Allen driver) and one insert tip!

### A. Full P4-One (v1 & v2) Fastener Schedule

| Fastener / Hardware | Size / Spec | Where Used | Qty (v1) | Qty (v2) |
| :--- | :--- | :--- | :---: | :---: |
| **Perimeter Enclosure Screws** | `M2.5 × 10 mm` SHCS (Allen Socket Head) | Clamps FrontBezel ↔ RearConsole (`8` perimeter bosses + `1` dual-purpose Waveshare top-corner through-bolt) | `9` | `9` |
| **Split-Seam Joining Screws** | `M2.5 × 10 mm` SHCS | Joins Left ↔ Right halves (`2` FrontBezel + `2` RearConsole floor + `2` RearConsole top/bottom side walls) | `6` | `6` |
| **Split-Seam Captive Hex Nuts** | `M2.5` DIN 934 Hex Nut (`5.0 mm` AF, `2.0 mm` thick) | Drops into the `6` captive hex nut indents on Right-half seam & side-wall retainers | `6` | `6` |
| **Detachable Wedge-Foot Screws** | `M2.5 × 10 mm` SHCS | Bolts `2×` 25° wedge feet onto rear floor sockets | `4` | `4` |
| **Display Retention Bar Screws** | `M2.5 × 6 mm` (or `M2.5 × 8 mm`) SHCS | Locks `2×` Display Bars to 4 FrontBezel anchors + 4 LCD standoffs | `8` | `8` |
| **Waveshare ESP32-P4 Screws** | `M2.5 × 6 mm` SHCS | Mounts Waveshare P4 PCB onto 3 inner standoffs (4th top-corner hole uses the dual-purpose `M2.5 × 10 mm` closure bolt) | `3` | `3` |
| **MCP23017 Standoff Screws** | `M2.5 × 6 mm` SHCS | Mounts `2×` DFR0626 MCP23017 boards (`2` screws each) | `4` | `4` |
| **TP4056 Retainer Screws** | `M2.5 × 8 mm` (or `M2.5 × 6 mm`) SHCS | Clamps `P4_Synth_TP4056_Retainer` onto `2×` brass heat-set pillars straddling the TP4056 | `2` | `2` |
| **Slide Fader Screws** | `M2.5 × 6 mm` (or `M2.5` self-tapping) | Secures `2×` 92 mm fader PCBs (`4` holes each) to FrontBezel_Left standoffs | `8` | `8` |
| **HTTM Retainer Bar Screws** *(v2 only)* | `M2.5 × 6 mm` SHCS | Secures `P4_Synth_HTTM_Retainer_v2` behind the 5 HTTM modules | `0` | `2` |
| **Brass Heat-Set Inserts** | `M2.5 × 4.0–5.0 mm` (`OD 3.8–4.0 mm`, `Ø3.6 mm` bore) | 8 perimeter + 1 dual-purpose pillar + 4 display bar + 3 P4 + 4 MCP23017 + 2 TP4056 retainer + 4 feet (+ 2 HTTM retainer on v2) | **`26`** | **`28`** |
| **Silicone Rubber Feet** | `20 × 12 × 1.0 mm` self-adhesive silicone pads | Drops into `2` recessed pockets per wedge foot | `4` | `4` |

> **Shopping Summary (Full P4-One)**: `19× M2.5×10 mm SHCS`, `25× M2.5×6–8 mm SHCS` (`27×` for v2), `6× M2.5 hex nuts`, `26× M2.5 heat-set inserts` (`28×` for v2), `4× 20×12 mm silicone feet`.

---

### B. P4-One Lite Fastener Schedule

Because **P4-One Lite** prints as a single piece (`204 × 165 mm`), there are **zero split-seam bolts or hex nuts**!

| Fastener / Hardware | Size / Spec | Where Used | Qty |
| :--- | :--- | :--- | :---: |
| **Perimeter Enclosure Screws** | `M2.5 × 10 mm` SHCS (Allen Socket Head) | Clamps FrontBezel ↔ RearConsole (`4` perimeter bosses + `1` dual-purpose Waveshare top-corner through-bolt) | `5` |
| **Detachable Wedge-Foot Screws** | `M2.5 × 10 mm` SHCS | Bolts `2×` 25° wedge feet onto rear floor sockets | `4` |
| **Display Retention Bar Screws** | `M2.5 × 6 mm` (or `M2.5 × 8 mm`) SHCS | Locks `2×` Display Bars to 4 FrontBezel anchors + 4 LCD standoffs | `8` |
| **Waveshare ESP32-P4 Screws** | `M2.5 × 6 mm` SHCS | Mounts Waveshare P4 PCB onto 3 inner standoffs (4th top-corner hole uses the dual-purpose `M2.5 × 10 mm` closure bolt) | `3` |
| **MCP23017 Standoff Screws** | `M2.5 × 6 mm` SHCS | Mounts `1×` DFR0626 MCP23017 (`0x20`) at bottom-center | `2` |
| **TP4056 Retainer Screws** | `M2.5 × 8 mm` (or `M2.5 × 6 mm`) SHCS | Clamps `P4_One_Lite_TP4056_Retainer` onto `2×` brass heat-set pillars straddling the TP4056 | `2` |
| **Brass Heat-Set Inserts** | `M2.5 × 4.0–5.0 mm` (`Ø3.6 mm` bore) | 4 perimeter + 1 dual-purpose pillar + 4 display bar + 3 P4 + 2 MCP23017 + 2 TP4056 retainer + 4 feet | **`20`** |
| **Silicone Rubber Feet** | `20 × 12 × 1.0 mm` self-adhesive silicone pads | Drops into `2` recessed pockets per wedge foot | `4` |

> **Shopping Summary (P4-One Lite)**: `9× M2.5×10 mm SHCS`, `15× M2.5×6–8 mm SHCS`, `20× M2.5 heat-set inserts`, `4× 20×12 mm silicone feet`.

---

## 4. 3D-Printed Enclosure Parts

Download the ready-to-print 3D enclosure files and slicer profiles from **[Printables](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35)** or **[MakerWorld](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107)**.

All STLs are pre-oriented with their build-plate face on `Z = 0` and engineered for **100% support-free FDM printing** (`0.4 mm` nozzle, `0.20 mm` layer height, `4–6` perimeters, `20%` gyroid infill, PLA+ / PETG / ASA).

### Full P4-One (`enclosure/output/p4-one/`)

| STL File | Qty | Print Size (mm) | Notes |
| :--- | :---: | :--- | :--- |
| `P4_Synth_FrontBezel_Left.stl` *(v1)* **or** `P4_Synth_FrontBezel_Left_v2.stl` *(v2)* | `1` | `114.0 × 165.0 × 10.0` | Face-down; v2 adds 5× HTTM touch button windows |
| `P4_Synth_FrontBezel_Right.stl` | `1` | `204.0 × 165.0 × 35.4` | Face-down; chamfered 7" viewport + dual-purpose Waveshare pillar + captive M2.5 nut pockets |
| `P4_Synth_RearConsole_Left.stl` | `1` | `114.0 × 165.0 × 36.0` | Floor-down; includes top/bottom side-wall M2.5 seam retainers |
| `P4_Synth_RearConsole_Right.stl` | `1` | `204.0 × 165.0 × 36.0` | Floor-down; includes `4×` captive M2.5 nut pockets (`2` floor + `2` side walls) |
| `P4_Synth_DisplayBar_x2.stl` | `2` | `10.0 × 140.0 × 3.2` | Flat on bed |
| `P4_Synth_WedgeFoot_x2.stl` | `2` | `52.9 × 100.0 × 28.0` | On side (`28 mm` tall) for maximum layer-line strength |
| `P4_Synth_FaderCap_x2.stl` | `2` | `12.0 × 22.0 × 14.9` | Upright (`Z = 0` skirt); low-profile concave synth fader caps hiding full tang |
| `P4_Synth_TP4056_Retainer.stl` | `1` | `8.0 × 33.6 × 5.7` | Flat bridge face down; clamps TP4056 onto cradle via `2×` M2.5 heat-set pillars |
| `P4_Synth_HTTM_Retainer_v2.stl` *(v2 only)* | `1` | `105.0 × 14.0 × 3.0` | Flat on bed; screws behind 5× HTTM modules |

### P4-One Lite (`enclosure/output/p4-one-lite/`)

| STL File | Qty | Print Size (mm) | Notes |
| :--- | :---: | :--- | :--- |
| `P4_One_Lite_FrontBezel.stl` | `1` | `204.0 × 165.0 × 35.4` | Single-piece, face-down; includes dual-purpose Waveshare clamping pillar |
| `P4_One_Lite_RearConsole.stl` | `1` | `204.0 × 165.0 × 36.0` | Single-piece, floor-down |
| `P4_One_Lite_DisplayBar_x2.stl` | `2` | `10.0 × 140.0 × 3.2` | Flat on bed |
| `P4_One_Lite_WedgeFoot_x2.stl` | `2` | `52.9 × 100.0 × 28.0` | On side (`28 mm` tall) |
| `P4_One_Lite_TP4056_Retainer.stl` | `1` | `8.0 × 33.6 × 5.7` | Flat bridge face down; clamps TP4056 onto cradle via `2×` M2.5 heat-set pillars |

---

## 5. Wiring & Consumables

- `22–24 AWG` silicone stranded hookup wire (red/black for LiPo → TP4056 → M19 Power Switch → Waveshare 5V/BAT)
- `26–28 AWG` ribbon / female-to-female DuPont jumper wires (`10 cm`) for EC11 encoders & faders → MCP23017
- `4-pin` Gravity `JST-PH` to DuPont I2C cables (included with DFRobot `DFR0626` boards)
- Double-sided `1 mm` acrylic foam tape (for securing the `835156` LiPo cell flat inside the battery bay)
- Optional: `2×` `5–10 cm` thin heat-shrink tubing + zip ties for tidy internal harness routing
