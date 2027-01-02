---
sidebar_position: 1
title: Modular PCB Kit Overview
---

# P4-One Modular PCB Kit

The **P4-One Modular PCB Kit** (`hardware/p4-one-pcbs/`) is a **5-board, 100% DIY hand-solderable** KiCad PCB system that replaces ~55+ loose DuPont wires, DFRobot `MCP23017` breakout boards, inline power diodes, and the bare `TP4056` + boost modules with flat **14-pin 1.0 mm Type-A FFC ribbons**, **JST-XH / JST-SH harnesses**, and a low-profile **Waveshare 40-pin GPIO HAT** — with **0.00 mm change** to the external enclosure dimensions of **P4-One** (`316 × 165 × 44 mm`) or **P4-One Lite** (`204 × 165 × 44 mm`).

:::tip Fabrication & 3D Enclosures Ready
- **Gerbers, BOMs, CPLs & 3D STEP files**: `hardware/p4-one-pcbs/<board>/fab/` and `3d/` (all 5 boards pass KiCad 9 DRC with **0 errors, 0 warnings, 0 unrouted, 0 parity issues**).
- **Standalone PCB-Edition Enclosures**: `enclosure/output/p4-one-pcb/` and `enclosure/output/p4-one-lite-pcb/` (keep the original off-the-shelf enclosures untouched while adding a flush-fit cradle for `p4_power_bms` and removing obsolete breakout bays).
:::

---

## The 5 Boards at a Glance

| Board | Dimensions | Layers / Spec | P4-One | P4-One Lite | Role |
| :--- | :---: | :---: | :---: | :---: | :--- |
| **`p4_power_bms`** | `58.0 × 36.0 mm` | 2L, `1.6 mm`, `1 oz` | Required | Required | USB-C 5V input → `TP4056` 1A 1S LiPo charger + `AO3401A`/`SS54` load-sharing power path + M19 power switch header + `MT3608` 5V 2A boost + `INA219` (`0x40`) I²C battery telemetry |
| **`p4_waveshare_hat`** | `53.0 × 24.0 mm` | 2L, `1.6 mm`, `1 oz` | Required | Required | Plugs onto Waveshare ESP32-P4 40-pin GPIO header: `5V` JST-XH entry + `SS54` blocking diode, `G21`/`G22` RC ADC filters, `14-pin FFC` trunk, `4-pin Qwiic` I²C to `p4_power_bms` |
| **`p4_ctrl_left`** | `58.0 × 94.0 mm` | 2L, `1.6 mm`, `1 oz` | Required | — | Left-panel 6× EC11 backplane (`ENC 5..10`), `2× MCP23017-E/SO` (`0x20`/`0x21`), dual `14-pin FFC` bridge (`J_BOT` + `J_HAT`), fader mezzanine/JST, and optional v2 `5× HTTM` touch header |
| **`p4_enc_bot`** | `118.0 × 15.0 mm` | 2L, `1.6 mm`, `1 oz` | Required | Optional | Under-display backplane plugging onto `ENC 1..4` (`1×5` female sockets for round-PCB EC11 modules) → single `14-pin FFC` cable to `p4_ctrl_left` |
| **`p4_fader_dual`** | `49.0 × 90.5 mm` | 2L, `1.6 mm`, `1 oz` | Optional* | — | Dual-mode `60 mm` slide fader carrier: accepts bare Bourns `PTA6043` THT slide pots and connects to `p4_ctrl_left` via either wire-free `1×4` mezzanine header (`J3↔J10`) or `2× 3-pin JST-PH` cables |

*\*If you already have pre-made 92 mm slide-fader breakout modules, you can plug them directly into `p4_ctrl_left J8/J9` and skip `p4_fader_dual`.*

---

## System Interconnect Topology

```mermaid
flowchart LR
    USBC["USB-C 5V Charger"] --> BMS["p4_power_bms<br/>(TP4056 + Load-Share + MT3608 + INA219)"]
    LIPO["1S LiPo Battery<br/>(JST-PH 2P)"] --> BMS
    M19["M19 Main Switch<br/>(JST-XH 2P)"] <--> BMS

    BMS -- "2-pin JST-XH (22 AWG)<br/>+5V_OUT -> J3" --> HAT["p4_waveshare_hat<br/>(40-Pin GPIO HAT)"]
    BMS -- "4-pin JST-SH Qwiic<br/>I2C + 3.3V (J4 <-> J4)" --> HAT

    HAT -- "14-pin 1.0mm FFC Type-A (~200mm)<br/>J2 <-> J12" --> CTRL["p4_ctrl_left<br/>(2x MCP23017 + ENC 5..10)"]
    CTRL -- "14-pin 1.0mm FFC Type-A (~120mm)<br/>J7 <-> J5" --> ENCBOT["p4_enc_bot<br/>(ENC 1..4 Under Display)"]
    CTRL -- "1x4 B2B Mezzanine (J10 <-> J3)<br/>OR 2x 3-pin JST-PH (J8/J9)" --> FADER["p4_fader_dual<br/>(2x Bourns PTA6043 Faders)"]
    CTRL -. "7-pin JST-SH (J11, optional v2)" .-> HTTM["5x HTTM Touch Buttons"]
```

---

## Board 3D Renders

### 1. `p4_power_bms` — 1S LiPo Charger, Load-Sharing, 5V Boost & INA219 Telemetry
![p4_power_bms Top Render](/img/pcbs/p4_power_bms_top.png)

### 2. `p4_waveshare_hat` — Waveshare ESP32-P4 40-Pin GPIO HAT
![p4_waveshare_hat Top Render](/img/pcbs/p4_waveshare_hat_top.png)

### 3. `p4_ctrl_left` — Left Control Backplane (`2× MCP23017` + `ENC 5..10`)
![p4_ctrl_left Top Render](/img/pcbs/p4_ctrl_left_top.png)

### 4. `p4_enc_bot` — Under-Display Encoder Backplane (`ENC 1..4`)
![p4_enc_bot Top Render](/img/pcbs/p4_enc_bot_top.png)

### 5. `p4_fader_dual` — Dual 60 mm Slide Fader Carrier
![p4_fader_dual Top Render](/img/pcbs/p4_fader_dual_top.png)

---

## Design Standards
- **100% Hand-Solderable**: Extended `0805` / `1206` HandSolder pads, `SOIC-28W` / `SOIC-8` / `SOT-23` ICs, and extended-pad `1.0 mm` FFC connectors (`0.56 × 1.90 mm` pads).
- **Strictly `+3V3` Peripherals**: Every peripheral (`MCP23017`, `EC11`, `Faders`, `HTTM`, `INA219`) runs on `+3V3`. `5V` is power input only (`p4_power_bms J3 → p4_waveshare_hat J3 → Waveshare Pins 2 & 4`).
- **Next Pages**:
  - **[PCB BOM & Cables](./pcb-bom)** — Complete consolidated SMD, THT, and cable shopping list across all 5 boards.
  - **[Connector Reference & Cable Interconnects](./pcb-connectors)** — Every connector's purpose, exact pinout, and board-to-board cable pairing.
