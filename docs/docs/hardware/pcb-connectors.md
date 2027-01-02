---
sidebar_position: 3
title: Connector Reference & Interconnects
---

# Connector Reference & Board-to-Board Interconnects

Complete guide to every connector on all **5 P4-One PCBs**: what each connector does, which connector pairs mate together, what exact cable or wire harness connects them, and the verified pin-by-pin pinouts straight from the KiCad boards.

---

## 1. Master Inter-Board Cable & Connection Matrix

| # | Source Board & Connector | Destination Board & Connector | Connection Medium | Signals Carried | Notes |
| :-: | :--- | :--- | :--- | :--- | :--- |
| **1** | **`p4_enc_bot`** `J5` (`J_BOT_FFC14`) | **`p4_ctrl_left`** `J7` (`J_BOT_FFC14`) | **14-pin `1.00 mm` Type-A FFC Ribbon** (`~120 mm`) | `+3V3`, `GND`, `ENC1..4` (`S1`, `S2`, `KEY`) | Flat, zero twist. Pin 1 of `J5` (`+3V3`) mates to Pin 14 of `J7` (`+3V3`) — mirrored by design. |
| **2** | **`p4_ctrl_left`** `J12` (`J_HAT_FFC14`) | **`p4_waveshare_hat`** `J2` (`J_HAT_FFC14`) | **14-pin `1.00 mm` Type-A FFC Ribbon** (`~200 mm`) | `+3V3`, `GND`, `I2C_SDA/SCL`, `FADER1/2`, `5× HTTM`, `INT_MCP1/2` | Flat, zero twist. Pin 1 of `J12` (`+3V3`) mates to Pin 14 of `J2` (`+3V3`) — mirrored by design. |
| **3** | **`p4_power_bms`** `J3` (`J_5V_OUT`) | **`p4_waveshare_hat`** `J3` (`J_PWR_5V`) | **2-pin `2.50 mm` JST-XH Cable** (`22 AWG`, `~100–150 mm`) | `+5V_OUT` → `+5V_EXT`, `GND` | Main 5V 2A power feed from `MT3608` boost to Waveshare `5V` (`Pins 2 & 4`) via `D1` (`SS54`). |
| **4** | **`p4_power_bms`** `J4` (`J_QWIIC`) | **`p4_waveshare_hat`** `J4` (`J_QWIIC`) | **4-pin `1.00 mm` JST-SH Qwiic Cable** (`~100–150 mm`) | `GND`, `+3V3`, `I2C_SDA`, `I2C_SCL` | Powers and reads `INA219` (`0x40`) battery telemetry on the shared `+3V3` I²C bus. |
| **5** | **`p4_power_bms`** `J5` (`J_PWR_SW`) | **M19 Latching Push-Button** (Chassis) | **2-pin `2.50 mm` JST-XH Pigtail** (`22 AWG`, `~100–150 mm`) | `V_SYS` ↔ `V_SYS_SW` | Interrupts `V_SYS` before `MT3608` boost so the battery charges even when the synth is switched OFF. |
| **6** | **1S LiPo Battery Pack** (`835156` 5000 mAh) | **`p4_power_bms`** `J2` (`J_LIPO_1S`) | **2-pin `2.00 mm` JST-PH Plug** (on battery) | `VBAT_PACK` (`+`), `GND` (`-`) | Always verify polarity with a multimeter before connecting! |
| **7a** | **`p4_fader_dual`** `J3` (`J_FAD_B2B`) | **`p4_ctrl_left`** `J10` (`J_FAD_B2B`) | **Direct Board-to-Board `1×4 2.54 mm` Mezzanine** (wire-free) | `+3V3`, `FADER1_WIPER`, `FADER2_WIPER`, `GND` | **Recommended** when using `p4_fader_dual` — plugs straight into `p4_ctrl_left J10` with zero wires. |
| **7b** | **`p4_fader_dual`** `J1, J2` *(or pre-made fader modules)* | **`p4_ctrl_left`** `J8, J9` (`J_FAD1/2_JST`) | **2× 3-pin `2.00 mm` JST-PH Cables** (`~100 mm`) | `+3V3`, `FADER_WIPER`, `GND` | Alternative to `7a` — use **either** the `1×4` mezzanine **or** the `JST-PH` cables, not both. |
| **8** | **`p4_ctrl_left`** `J11` (`J_HTTM_V2`) | **5× HTTM Touch Buttons** *(v2 enclosure only)* | **7-pin `1.00 mm` JST-SH Pigtail** (`~100 mm`) | `+3V3`, `GND`, `PLAY`, `PAUSE`, `REC`, `MUTE`, `SHIFT` | Optional — leave unpopulated on P4-One v1 builds. |
| **9** | **`p4_waveshare_hat`** `J1` (`WAVESHARE_P4_40P`) | **Waveshare ESP32-P4 40-Pin GPIO** | **Direct Plug-On `2×20 2.54 mm` Female Socket** | `+3V3`, `+5V`, `GND`, `I2C`, `ADC1_CH5/6`, `INT`, `HTTM` | Plugs straight onto the Waveshare ESP32-P4-WIFI6-DEV-KIT 40-pin header. |
| **10** | **`p4_enc_bot`** `J1–J4` & **`p4_ctrl_left`** `J1–J6` | **10× Round-PCB EC11 Modules** | **Direct Plug-On `1×5 2.54 mm` Female Sockets** | `+3V3`, `KEY`, `S2`, `S1`, `GND` | EC11 module 5-pin headers plug directly into the sockets — zero encoder wires. |

---

## 2. Per-Board Connector Reference & Pinouts

### Board 1: `p4_power_bms` (Power, 1S LiPo Charger, Boost & INA219)

| Ref | Label | Physical Connector | Connects To | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`J1`** | `USB_C_5V` | 6-Pin USB Type-C (`USB4125-GF-A`) | External 5V USB-C charger | 5V charging + load-sharing input (`CC1`/`CC2` pulled down with `5.1 kΩ` for USB-C PD 5V negotiation). |
| **`J2`** | `J_LIPO_1S` | 2-Pin JST-PH `2.00 mm` Vertical | 1S LiPo Battery (`3.7V` nom) | `Pin 1: VBAT_PACK (+)` \| `Pin 2: GND (-)`. |
| **`J3`** | `J_5V_OUT` | 2-Pin JST-XH `2.50 mm` Vertical | `p4_waveshare_hat J3` (via 22 AWG JST-XH) | `Pin 1: +5V_OUT` \| `Pin 2: GND`. Regulated `5.0V / 2A` output from `MT3608` boost. |
| **`J4`** | `J_QWIIC` | 4-Pin JST-SH `1.00 mm` Horizontal | `p4_waveshare_hat J4` (via Qwiic cable) | `Pin 1: GND` \| `Pin 2: +3V3` \| `Pin 3: I2C_SDA` \| `Pin 4: I2C_SCL`. Reads `INA219` (`0x40`). |
| **`J5`** | `J_PWR_SW` | 2-Pin JST-XH `2.50 mm` Vertical | M19 Main Power Switch (via JST-XH pigtail) | `Pin 1: V_SYS` \| `Pin 2: V_SYS_SW`. Latching switch enables/disables the `MT3608` 5V boost. |
| **`J6`** | `J_STAT_ADC` | 1×4 `2.54 mm` Male Pin Header *(optional)* | Spare MCU GPIOs (if desired) | `Pin 1: STAT_CHRG#` \| `Pin 2: STAT_STDBY#` \| `Pin 3: VBAT_ADC` (`100k/100k` divider) \| `Pin 4: GND`. |

---

### Board 2: `p4_waveshare_hat` (Waveshare ESP32-P4 40-Pin HAT)

| Ref | Label | Physical Connector | Connects To | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`J1`** | `WAVESHARE_P4_40P` | `2×20` `2.54 mm` Female Socket | Waveshare ESP32-P4 40-pin header | Direct plug-on HAT interface (see active GPIO pin table below). |
| **`J2`** | `J_HAT_FFC14` | 14-Pin `1.00 mm` Bottom-Contact FFC | `p4_ctrl_left J12` (via `~200 mm` Type-A FFC) | Single flat ribbon carrying I²C, `+3V3`, `GND`, both fader wipers, both `MCP23017` interrupts, and 5× HTTM signals. |
| **`J3`** | `J_PWR_5V` | 2-Pin JST-XH `2.50 mm` Vertical | `p4_power_bms J3` (via 22 AWG JST-XH) | `Pin 1: +5V_EXT` (through `D1` `SS54` → Waveshare `5V` Pins 2 & 4) \| `Pin 2: GND`. |
| **`J4`** | `J_QWIIC` | 4-Pin JST-SH `1.00 mm` Horizontal | `p4_power_bms J4` (via Qwiic cable) | `Pin 1: GND` \| `Pin 2: +3V3` \| `Pin 3: I2C_SDA` \| `Pin 4: I2C_SCL`. |

#### `p4_waveshare_hat J2` (`J_HAT_FFC14`) ↔ `p4_ctrl_left J12` Pinout (Type-A Flat Ribbon)

| `HAT J2` Pin | `CTRL_LEFT J12` Pin | Signal | Waveshare 40-Pin Header (`J1`) |
| :-: | :-: | :--- | :--- |
| **1** | **14** | `INT_MCP1` | Pin 21 (`GPIO 33` / `INT_MCP1`) |
| **2** | **13** | `INT_MCP2` | Pin 19 (`GPIO 32` / `INT_MCP2`) |
| **3** | **12** | `HTTM_PLAY` | Pin 18 (`GPIO 4`) |
| **4** | **11** | `HTTM_PAUSE` | Pin 16 (`GPIO 5`) |
| **5** | **10** | `HTTM_REC` | Pin 15 (`GPIO 6`) |
| **6** | **9** | `HTTM_MUTE` | Pin 13 (`GPIO 20`) |
| **7** | **8** | `HTTM_SHIFT` | Pin 7 (`GPIO 23`) |
| **8** | **7** | `FADER2_WIPER` (`→ RC → FADER2_ADC`) | Pin 12 (`GPIO 22`, `ADC1_CH6`) |
| **9** | **6** | `FADER1_WIPER` (`→ RC → FADER1_ADC`) | Pin 11 (`GPIO 21`, `ADC1_CH5`) |
| **10** | **5** | `GND` | Pins 6, 9, 14, 20, 25, 30, 34, 39 |
| **11** | **4** | `I2C_SCL` | Pin 5 (`GPIO 8`) |
| **12** | **3** | `I2C_SDA` | Pin 3 (`GPIO 7`) |
| **13** | **2** | `GND` | Pins 6, 9, 14, 20, 25, 30, 34, 39 |
| **14** | **1** | `+3V3` | Pins 1, 17 |

---

### Board 3: `p4_ctrl_left` (Left Control Backplane — `2× MCP23017` + `ENC 5..10`)

| Ref | Label | Physical Connector | Connects To | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`J1–J6`** | `ENC5..10_SOCKET` | `6×` 1×5 `2.54 mm` Female Sockets | Round-PCB EC11 modules (`ENC 5..10`) | Direct plug-on sockets: `1:+3V3` \| `2:KEY` \| `3:S2` \| `4:S1` \| `5:GND`. |
| **`J7`** | `J_BOT_FFC14` | 14-Pin `1.00 mm` Bottom-Contact FFC | `p4_enc_bot J5` (via `~120 mm` Type-A FFC) | Receives `ENC 1..4` (`S1, S2, KEY`) from under-display board and supplies `+3V3` + `GND`. |
| **`J8`** | `J_FAD1_JST` | 3-Pin JST-PH `2.00 mm` Vertical | `p4_fader_dual J1` or pre-made Fader 1 | `1:+3V3` \| `2:FADER1_WIPER` \| `3:GND`. |
| **`J9`** | `J_FAD2_JST` | 3-Pin JST-PH `2.00 mm` Vertical | `p4_fader_dual J2` or pre-made Fader 2 | `1:+3V3` \| `2:FADER2_WIPER` \| `3:GND`. |
| **`J10`** | `J_FAD_B2B` | 1×4 `2.54 mm` Female Socket | `p4_fader_dual J3` (direct B2B plug-in) | `1:+3V3` \| `2:FADER1_WIPER` \| `3:FADER2_WIPER` \| `4:GND`. |
| **`J11`** | `J_HTTM_V2` | 7-Pin JST-SH `1.00 mm` Horizontal | 5× HTTM touch buttons (v2 only) | `1:+3V3` \| `2:GND` \| `3:PLAY` \| `4:PAUSE` \| `5:REC` \| `6:MUTE` \| `7:SHIFT`. |
| **`J12`** | `J_HAT_FFC14` | 14-Pin `1.00 mm` Bottom-Contact FFC | `p4_waveshare_hat J2` (via `~200 mm` Type-A FFC) | Main uplink trunk to Waveshare ESP32-P4 HAT (see pinout table above). |

---

### Board 4: `p4_enc_bot` (Under-Display Encoder Backplane — `ENC 1..4`)

| Ref | Label | Physical Connector | Connects To | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`J1–J4`** | `ENC1..4_SOCKET` | `4×` 1×5 `2.54 mm` Female Sockets | Round-PCB EC11 modules (`ENC 1..4`) | Direct plug-on sockets: `1:+3V3` \| `2:KEY` \| `3:S2` \| `4:S1` \| `5:GND`. |
| **`J5`** | `J_BOT_FFC14` | 14-Pin `1.00 mm` Bottom-Contact FFC | `p4_ctrl_left J7` (via `~120 mm` Type-A FFC) | Bundles all 4 under-display encoders into a single flat ribbon. |

#### `p4_enc_bot J5` ↔ `p4_ctrl_left J7` Pinout (Type-A Flat Ribbon)

| `ENC_BOT J5` Pin | `CTRL_LEFT J7` Pin | Signal |
| :-: | :-: | :--- |
| **1** | **14** | `+3V3` |
| **2** | **13** | `ENC1_S1` |
| **3** | **12** | `ENC1_S2` |
| **4** | **11** | `ENC1_KEY` |
| **5** | **10** | `ENC2_S1` |
| **6** | **9** | `ENC2_S2` |
| **7** | **8** | `ENC2_KEY` |
| **8** | **7** | `ENC3_S1` |
| **9** | **6** | `ENC3_S2` |
| **10** | **5** | `ENC3_KEY` |
| **11** | **4** | `ENC4_S1` |
| **12** | **3** | `ENC4_S2` |
| **13** | **2** | `ENC4_KEY` |
| **14** | **1** | `GND` |

---

### Board 5: `p4_fader_dual` (Dual 60 mm Slide Fader Carrier)

| Ref | Label | Physical Connector | Connects To | Purpose |
| :--- | :--- | :--- | :--- | :--- |
| **`J1`** | `J_FAD1_JST` | 3-Pin JST-PH `2.00 mm` Vertical *(optional)* | `p4_ctrl_left J8` (via 3P JST-PH cable) | `1:+3V3` \| `2:FADER1_WIPER` \| `3:GND`. |
| **`J2`** | `J_FAD2_JST` | 3-Pin JST-PH `2.00 mm` Vertical *(optional)* | `p4_ctrl_left J9` (via 3P JST-PH cable) | `1:+3V3` \| `2:FADER2_WIPER` \| `3:GND`. |
| **`J3`** | `J_FAD_B2B` | 1×4 `2.54 mm` Male Pin Header | `p4_ctrl_left J10` (direct B2B plug-in) | **Top → Bottom (front view)**: `1:+3V3` (square pad) \| `2:FADER1_WIPER` \| `3:FADER2_WIPER` \| `4:GND`. |
