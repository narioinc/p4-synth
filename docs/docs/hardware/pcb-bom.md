---
sidebar_position: 2
title: PCB BOM & Cables
---

# Modular PCB Kit — Bill of Materials & Cables

Consolidated shopping list for all **5 PCBs** in the P4-One Modular PCB Kit (`hardware/p4-one-pcbs/`). All part numbers are verified against the exported KiCad fabrication BOMs (`fab/*_bom.csv`).

:::tip Ordering Tip
Order a few extra of the inexpensive `0805` / `1206` passives and `SS54` diodes as spares. If you are only building **P4-One Lite**, you only need the parts listed for **`p4_power_bms`** and **`p4_waveshare_hat`** (see the [Per-Board Breakdown](#6-per-board-bom-breakdown) below).
:::

---

## 1. SMD Semiconductors (ICs, MOSFET, Diodes, LEDs)

| Part | Package | Total Qty | Boards & Refs | Reference MPN |
| :--- | :--- | :---: | :--- | :--- |
| **MCP23017** (16-bit I²C GPIO Expander) | `SOIC-28W` (`1.27 mm` pitch) | **2** | `p4_ctrl_left` (`U1, U2`) | `MCP23017-E/SO` (Microchip) |
| **TP4056** (1A Standalone 1S LiPo Charger) | `SOP-8-EP` (`SOIC-8` w/ exposed pad) | **1** | `p4_power_bms` (`U1`) | `TP4056-42-ESOP8` (NanJing) |
| **MT3608** (1.2 MHz 2A Step-Up Boost) | `SOT-23-6` | **1** | `p4_power_bms` (`U2`) | `MT3608` (Aerosemi) |
| **INA219** (I²C Current/Voltage/Power Monitor, `0x40`) | `SOIC-8` | **1** | `p4_power_bms` (`U3`) | `INA219AIDR` (TI) |
| **AO3401A** (30V 4A P-Channel MOSFET, Load-Sharing) | `SOT-23` | **1** | `p4_power_bms` (`Q1`) | `AO3401A` (AOS) |
| **SS54** (40V 5A Schottky Diode) | `SMA` or `SMB` (universal pad) | **3** | `p4_power_bms` (`D1, D4`), `p4_waveshare_hat` (`D1`) | `SS54` (Vishay) |
| **Red LED** (Charging Indicator) | `0805` | **1** | `p4_power_bms` (`D2`) | `LTST-C170CKT` (Lite-On) |
| **Green LED** (Charge Complete Indicator) | `0805` | **1** | `p4_power_bms` (`D3`) | `LTST-C170KGKT` (Lite-On) |

---

## 2. SMD Passives (Capacitors, Resistors, Inductor)

| Value / Spec | Package | Total Qty | Boards & Refs | Reference MPN |
| :--- | :--- | :---: | :--- | :--- |
| **100 nF** 50V X7R MLCC | `0805` | **10** | `bms` (`C5,C6`), `ctrl_left` (`C1,C2`), `hat` (`C1–C3`), `enc_bot` (`C1`), `fader` (`C1,C2`) | `CL21B104KBCNNNC` (Samsung) |
| **10 µF** 25V X5R MLCC | `0805` | **2** | `p4_power_bms` (`C1`), `p4_ctrl_left` (`C3`) | `CL21A106KAYNNNE` (Samsung) |
| **22 µF** 25V X5R MLCC | `1206` | **3** | `p4_power_bms` (`C2–C4`) | `CL31A226KAHNNNE` (Samsung) |
| **1 kΩ** 1% Resistor | `0805` | **4** | `p4_power_bms` (`R4, R5`), `p4_waveshare_hat` (`R1, R2`) | `RC0805FR-071KL` (Yageo) |
| **10 kΩ** 1% Resistor | `0805` | **4** | `p4_ctrl_left` (`R1–R4`) | `RC0805FR-0710KL` (Yageo) |
| **100 kΩ** 1% Resistor | `0805` | **3** | `p4_power_bms` (`R6, R9, R10`) | `RC0805FR-07100KL` (Yageo) |
| **5.1 kΩ** 1% Resistor (USB-C CC1/CC2) | `0805` | **2** | `p4_power_bms` (`R1, R2`) | `RC0805FR-075K1L` (Yageo) |
| **1.2 kΩ** 1% Resistor (TP4056 1.0A PROG) | `0805` | **1** | `p4_power_bms` (`R3`) | `RC0805FR-071K2L` (Yageo) |
| **3.0 kΩ** 1% Resistor (MT3608 5.0V FB Bot) | `0805` | **1** | `p4_power_bms` (`R8`) | `RC0805FR-073KL` (Yageo) |
| **22 kΩ** 1% Resistor (MT3608 5.0V FB Top) | `0805` | **1** | `p4_power_bms` (`R7`) | `RC0805FR-0722KL` (Yageo) |
| **0.05 Ω** (`50 mΩ`) 1% 0.5W Current-Sense Shunt | `1206` | **1** | `p4_power_bms` (`R11`) | `CSR1206FKR050` (Stackpole) |
| **4.7 µH** 3.5A Shielded Power Inductor | `6.3 × 6.3 mm` (`6045`/`6028`) | **1** | `p4_power_bms` (`L1`) | `SRN6045-4R7M` (Bourns) |

---

## 3. SMD Connectors (Mounted on PCBs)

| Connector | Total Qty | Boards & Refs | Reference MPN |
| :--- | :---: | :--- | :--- |
| **14-Pin `1.00 mm` Right-Angle Bottom-Contact FFC/FPC** | **4** | `p4_enc_bot` (`J5`), `p4_ctrl_left` (`J7, J12`), `p4_waveshare_hat` (`J2`) | `200528-0140` (Molex) |
| **4-Pin `1.00 mm` Horizontal JST-SH (Qwiic / Stemma QT)** | **2** | `p4_power_bms` (`J4`), `p4_waveshare_hat` (`J4`) | `SM04B-SRSS-TB` (JST) |
| **6-Pin Power-Only USB Type-C Receptacle (Horizontal)** | **1** | `p4_power_bms` (`J1`) | `USB4125-GF-A` (GCT) |
| **7-Pin `1.00 mm` Horizontal JST-SH** *(optional, v2 HTTM only)* | **1** | `p4_ctrl_left` (`J11`) | `SM07B-SRSS-TB` (JST) |

---

## 4. Through-Hole (THT) Connectors & Slide Potentiometers

| Part | Total Qty | Boards & Refs | Reference MPN |
| :--- | :---: | :--- | :--- |
| **1×5 `2.54 mm` Vertical Female Header Socket** (`8.5 mm` height, for round-PCB EC11 modules) | **10** | `p4_enc_bot` (`J1–J4`), `p4_ctrl_left` (`J1–J6`) | `PPTC051LFBN-RC` (Sullins) |
| **2×20 `2.54 mm` Low-Profile Vertical Female Header Socket** (Waveshare 40-pin GPIO) | **1** | `p4_waveshare_hat` (`J1`) | `PPTC202LFBN-RC` (Sullins) |
| **1×4 `2.54 mm` Vertical Female Header Socket** (Fader B2B Mezzanine) | **1** | `p4_ctrl_left` (`J10`) | `PPTC041LFBN-RC` (Sullins) |
| **1×4 `2.54 mm` Vertical Male Pin Header** (Fader Mezzanine + optional BMS Status/ADC) | **2** | `p4_fader_dual` (`J3`), `p4_power_bms` (`J6`, optional) | `PREC004SAAN-RC` / `22-28-4040` |
| **2-Pin `2.50 mm` Vertical JST-XH Header** (5V Out, 5V In, M19 Power Switch) | **3** | `p4_power_bms` (`J3, J5`), `p4_waveshare_hat` (`J3`) | `B2B-XH-A` (JST) |
| **2-Pin `2.00 mm` Vertical JST-PH Header** (1S LiPo Battery Input) | **1** | `p4_power_bms` (`J2`) | `B2B-PH-K-S` (JST) |
| **3-Pin `2.00 mm` Vertical JST-PH Header** *(optional — only if using cabled faders)* | **4** | `p4_ctrl_left` (`J8, J9`), `p4_fader_dual` (`J1, J2`) | `B3B-PH-K-S` (JST) |
| **60 mm Travel `10 kΩ` Linear Slide Potentiometer** (`75 mm` body, bare THT) | **2** | `p4_fader_dual` (`RV1, RV2`) | `PTA6043-2015CPB103` (Bourns) |

---

## 5. Inter-Board Cables & Harnesses

| Cable | Exact Specification | Qty | Connects |
| :--- | :--- | :---: | :--- |
| **14-Pin `1.00 mm` FFC Ribbon (Short)** | **Type-A (same-side contacts)**, `~120 mm` length | **1** | `p4_enc_bot J5` ↔ `p4_ctrl_left J7` |
| **14-Pin `1.00 mm` FFC Ribbon (Long)** | **Type-A (same-side contacts)**, `~200 mm` length | **1** | `p4_ctrl_left J12` ↔ `p4_waveshare_hat J2` |
| **4-Pin `1.00 mm` JST-SH Qwiic Cable** | Female-to-Female, `~100–150 mm` | **1** | `p4_power_bms J4` ↔ `p4_waveshare_hat J4` |
| **2-Pin `2.50 mm` JST-XH Power Cable** | Female-to-Female, **22 AWG** (2A capable), `~100–150 mm` | **1** | `p4_power_bms J3` ↔ `p4_waveshare_hat J3` |
| **2-Pin `2.50 mm` JST-XH Switch Pigtail** | Female-to-bare leads, **22 AWG**, `~100–150 mm` | **1** | `p4_power_bms J5` → M19 main power switch |
| **2-Pin `2.00 mm` JST-PH Battery Lead** | Pre-attached on 1S LiPo packs *(always verify `+`/`-` polarity!)* | **1** | 1S LiPo battery → `p4_power_bms J2` |
| **3-Pin `2.00 mm` JST-PH Cables** *(optional)* | Female-to-Female, `~100 mm` | **2** | `p4_ctrl_left J8/J9` ↔ `p4_fader_dual J1/J2` (or pre-made fader modules) |
| **7-Pin `1.00 mm` JST-SH Cable** *(optional)* | Female-to-pigtail, `~100 mm` | **1** | `p4_ctrl_left J11` → v2 `5× HTTM` touch buttons |

:::warning FFC Contact Orientation & LiPo Polarity
1. **FFC Cables MUST be Type-A (same-side contacts)**: All four 14-pin FFC sockets are bottom-contact on `F.Cu` and their pin assignments are explicitly mirrored on mating boards so a standard flat **Type-A** ribbon plugs in with zero twist. Do **not** use Type-B (opposite-side) ribbons.
2. **Verify LiPo JST-PH Polarity**: Pin 1 of `p4_power_bms J2` is `VBAT+` and Pin 2 is `GND`. Different LiPo vendors wire JST-PH plugs in opposite polarities — check with a multimeter before plugging in!
:::

---

## 6. Per-Board BOM Breakdown

| Board | Used In | Unique Line Items | Key Components |
| :--- | :--- | :---: | :--- |
| **`p4_power_bms`** | P4-One & Lite | 23 | `TP4056`, `MT3608`, `INA219`, `AO3401A`, `2× SS54`, `4.7µH`, `0.05Ω` shunt, `USB-C 6P`, `JST-PH 2P`, `2× JST-XH 2P`, `JST-SH 4P` |
| **`p4_waveshare_hat`** | P4-One & Lite | 7 | `2×20` female socket, `SS54`, `14P FFC`, `JST-XH 2P`, `JST-SH 4P`, `2× 1kΩ` + `3× 100nF` |
| **`p4_ctrl_left`** | P4-One | 10 | `2× MCP23017-E/SO`, `6× 1×5` EC11 sockets, `2× 14P FFC`, `1×4` B2B socket, `2× JST-PH 3P`, `JST-SH 7P`, `4× 10kΩ`, `2× 100nF`, `10µF` |
| **`p4_enc_bot`** | P4-One *(opt. Lite)* | 3 | `4× 1×5` EC11 sockets, `14P FFC`, `100nF` |
| **`p4_fader_dual`** | P4-One *(optional)* | 4 | `2× Bourns PTA6043`, `1×4` male pin header, `2× JST-PH 3P`, `2× 100nF` |
