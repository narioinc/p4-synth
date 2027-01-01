---
sidebar_position: 3
title: P4-One Wiring & Pinouts
---

# P4-One (v1 & v2) — Wiring Diagram & Pinouts

Complete conflict-free wiring guide for the full **P4-One** desktop console: **10 × EC11 Rotary Encoders (with push-switches)**, **2 × 92 mm Slide Faders**, optional **5 × HTTM Capacitive Touch Buttons (v2)**, **2 × DFRobot Gravity MCP23017 (`DFR0626`)**, **835156 5000 mAh LiPo + TP4056 + M19 Power Switch**, and **Waveshare 7" DSI Touch LCD Type A**.

> **Zero Peripheral Conflicts (Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2):**
> - **ES8311 Audio Codec + NS4150B Speaker PA**: `GPIO 7, 8, 9, 10, 11, 12, 13, 53` (`GPIO 7/8` I²C bus is safely shared)
> - **ESP32-C6 4-Bit SDIO + Reset**: `GPIO 14, 15, 16, 17, 18, 19, 54`
> - **microSD 4-Bit SDMMC Slot 0**: `GPIO 39, 40, 41, 42, 43, 44`
> - **USB Console UART0**: `GPIO 37, 38`

---

## 1. Power & Charging Wiring (`LiPo → TP4056 → M19 → Waveshare P4`)

```text
  [USB-C Charger Input]
           │
           ▼
  ┌──────────────────┐        ┌────────────────────────────┐
  │  TP4056 Module   │        │  835156 5000 mAh LiPo Cell │
  │  (Left Wall)     │  B+ ──►│  (+) Red                   │
  │                  │  B- ──►│  (-) Black                 │
  │  OUT+ ───┐       │        └────────────────────────────┘
  │  OUT- ───┼───────┼──────────────────────────────────────► Common GND
  └──────────┼───────┘
             │
             ▼
  ┌─────────────────────────┐
  │  M19 Latching Power SW  │  (Top-Rear Wall)
  │  COM ◄── TP4056 OUT+    │
  │  NO  ──► 5V Boost (~5.3V) ──►|── (SB540 5A Schottky) ──► Waveshare 5V Power In
  └─────────────────────────┘   band toward Waveshare 5V
```

> **USB Programming Port Back-Feed Protection (`SB540`)**: Place a **Vishay `SB540` (`40 V`, `5 A` DO-201AD Schottky diode)** inline between the `5V` boost output and the Waveshare `5V` pin with the **silver/grey cathode band pointing toward the Waveshare `5V` pin**, and sleeve it in heat-shrink tubing. This prevents `5V` from your PC's USB-C programming cable from back-feeding into the boost converter, TP4056, or LiPo cell when both are connected simultaneously. Trim the boost converter output to **`~5.30–5.35 V`** before the diode so the Waveshare `5V` rail sees `~4.95–5.0 V` under load. For best TP4056 charge termination, keep **M19 OFF** while charging.

> **Logic Voltage Warning**: Power both **DFRobot MCP23017** boards (`+`), both **Slide Faders** (`VCC`), and any **HTTM touch modules** strictly from the Waveshare **`3.3V`** rail (never `5V`) so I²C logic levels and ADC fader wipers stay within the ESP32-P4's `3.3V` maximum rating.

---

## 2. DFRobot Gravity MCP23017 (`DFR0626`) DIP Switch Setup

| Board | I²C Address | Address Bits (`A2, A1, A0`) | DIP Switch (`A2, A1, A0`) | Role |
| :--- | :---: | :---: | :---: | :--- |
| **MCP1** | `0x20` | `0, 0, 0` | `ON, ON, ON` | Quadrature `A/B` for **ENC 1 – ENC 8** (`16` pins) |
| **MCP2** | `0x21` | `0, 0, 1` | `ON, ON, OFF` | Quadrature `A/B` for **ENC 9 – ENC 10** (`4` pins) + Push-Switches for **ENC 1 – ENC 10** (`10` pins) + `2` spare |

> **Reading the 3-Position DIP Switch (`ON KE` vs `1 2 3`) — Active-Low on `DFR0626`:**
> - On the DFRobot Gravity `DFR0626` board, each DIP switch pulls its address pin (`A0`/`A1`/`A2`) to **GND (`0`)** when slid to **`ON`** (the side marked **`ON / KE`**), and leaves it pulled **HIGH (`1`)** when slid to **`1 2 3` (OFF)**.
> - **MCP1 (`0x20` = `0, 0, 0`):** slide all 3 switches (`A0`, `A1`, `A2`) toward the **`ON / KE`** side.
> - **MCP2 (`0x21` = `0, 0, 1`):** slide **`A1` and `A2`** toward **`ON / KE`**, and leave **`A0`** on the **`1 2 3` (OFF)** side.

---

## 3. Control Surface Connection Diagram

```text
               WAVESHARE ESP32-P4-WIFI6-DEV-KIT (40-Pin Header)
  ┌─────────────────────────────────────────────────────────────────────────┐
  │  3.3V / GND      GPIO 7 (SDA)       GPIO 2 (INT1)    GPIO 22 (ADC1_CH6) │
  │  (Power Bus)     GPIO 8 (SCL)       GPIO 3 (INT2)    GPIO 23 (ADC1_CH7) │
  └───────┬────────────────┬─────────────────┬────────────────────┬─────────┘
          │                │                 │                    │
          │ 3.3V & GND     │ Shared I2C Bus  │ Interrupts         │ Fader Wipers
          │ (all devices)  │ (G7=D, G8=C)    │ (IA only; IB=NC)   │
          │                │                 │                    │
          ├──► FADER 1 (92mm 10k): VCC=3.3V, GND=GND, OTA ◄───────┼── GPIO 22
          ├──► FADER 2 (92mm 10k): VCC=3.3V, GND=GND, OTA ◄───────┴── GPIO 23
          │                │                 │
          ├────────────────┼─────────────────┼─────────────────────┐
          │                ├─────────────────┼─────────────────────┼────────┐
          │                │                 ├─────────────────────┼────────┼────────┐
          ▼                ▼                 ▼                     ▼        ▼        ▼
       (+ / -)          (D / C)          (IA=G2)                (+ / -)  (D / C)  (IA=G3)
  ┌────────────────────────────────────────────┐   ┌────────────────────────────────────────────┐
  │  DFRobot Gravity MCP23017 #1 (0x20)        │   │  DFRobot Gravity MCP23017 #2 (0x21)        │
  │  DIP: A2=0, A1=0, A0=0                     │   │  DIP: A2=0, A1=0, A0=1                     │
  │  Gravity I2C: +=3.3V  -=GND  D=G7  C=G8    │   │  Gravity I2C: +=3.3V  -=GND  D=G7  C=G8    │
  │  Interrupt:   IA -> GPIO 2  (IB = NC)      │   │  Interrupt:   IA -> GPIO 3  (IB = NC)      │
  ├────────────────────────────────────────────┤   ├────────────────────────────────────────────┤
  │  PA0..PA7 : ENC 1..4  (S1/S2 phase pairs)  │   │  PA0..PA3 : ENC 9..10 (S1/S2 phase pairs)  │
  │  PB0..PB7 : ENC 5..8  (S1/S2 phase pairs)  │   │  PA4..PA7 : ENC 1..4  (KEY push-switches)  │
  └────────────────────────────────────────────┘   │  PB0..PB5 : ENC 5..10 (KEY push-switches)  │
                                                   │  PB6..PB7 : 2 SPARE DIGITAL PINS           │
                                                   └────────────────────────────────────────────┘
```

> **Shared I²C Bus (`MCP1` + `MCP2` in parallel):** Both `MCP23017 #1 (0x20)` and `MCP23017 #2 (0x21)` connect in parallel to **`3.3V` (`+`)**, **`GND` (`-`)**, **`GPIO 7` (`D` / `SDA`)**, and **`GPIO 8` (`C` / `SCL`)** — only their DIP switches differ (`0x20` vs `0x21`).
>
> **Interrupts (`IA` only, leave `IB` unconnected):** The MCP23017 supports **interrupt mirroring (`IOCON.MIRROR = 1`)**, which ORs both Port A and Port B onto `IA`, so `IB` is never needed. The current Layer 1 driver polls both MCP23017 chips directly over I²C, so wiring `IA → GPIO 2 / GPIO 3` is optional today (recommended to future-proof for interrupt-driven wake).

> **Why `GPIO 22` & `GPIO 23` for the Faders?** On ESP32-P4, `ADC1_CH0..3` (`GPIO 16–19`) are occupied by the onboard ESP32-C6 4-bit SDIO Wi-Fi link. **`GPIO 22` (`ADC1_CH6`)** and **`GPIO 23` (`ADC1_CH7`)** are 100% free on the Waveshare 40-pin header.

---

## 4. Waveshare ESP32-P4 ↔ Bus, Fader & Display Pinout

| Waveshare ESP32-P4 Pin | Signal | Connects To | Notes |
| :--- | :--- | :--- | :--- |
| **3.3V** | Power | `MCP1 (+)`, `MCP2 (+)`, `Fader 1/2 VCC`, `HTTM VCC` (v2) | **Strictly 3.3V** |
| **GND** | Ground | `MCP1 (-)`, `MCP2 (-)`, `Fader 1/2 GND`, `HTTM GND` (v2) | Common ground bus |
| **GPIO 7** | `I2C_SDA` | `MCP1 D (SDA)` + `MCP2 D (SDA)` | Shared with ES8311 (`0x18`) & 7" DSI Touch (`0x5D`/`0x14`) |
| **GPIO 8** | `I2C_SCL` | `MCP1 C (SCL)` + `MCP2 C (SCL)` | `400 kHz` I²C fast mode |
| **GPIO 2** | `INT_MCP1` | `MCP1 IA` (`IOCON.MIRROR=1`, open-drain) | Optional interrupt-driven encoder wake |
| **GPIO 3** | `INT_MCP2` | `MCP2 IA` (`IOCON.MIRROR=1`, open-drain) | Optional interrupt wake for ENC 9–10 & switches |
| **GPIO 22** | `ADC1_CH6` | **Fader 1** `OTA` (wiper) | Add `0.1 µF` ceramic cap from `GPIO 22` to `GND` |
| **GPIO 23** | `ADC1_CH7` | **Fader 2** `OTA` (wiper) | Add `0.1 µF` ceramic cap from `GPIO 23` to `GND` |
| **MIPI-DSI 15-pin FPC** | DSI + Touch + Power | Waveshare 7" DSI Touch LCD Type A | Single flat ribbon cable |
| **U.FL / IPEX** | `2.4 GHz` Wi-Fi RF | Bulkhead SMA-Female pigtail (Top-Rear Wall) | Keep bend radius `>= 9 mm` |

---

## 5. 10 × EC11 Rotary Encoder Pinout (`MCP1` & `MCP2`)

Front-panel physical numbering (looking at the synth face):

```text
  [ Left 2×3 Matrix (next to faders) ]        [ 7" DSI Display ]
       ENC 5      ENC 6
       ENC 7      ENC 8
       ENC 9      ENC 10                  ENC 1   ENC 2   ENC 3   ENC 4
```

Enable internal `100 kΩ` pull-ups (`GPPUA = 0xFF`, `GPPUB = 0xFF`) on both MCP23017 boards — **no external pull-up resistors needed**.

> **EC11 Breakout PCB Pinout (`5V`, `GND`, `KEY`, `S1`, `S2`):**
> - **`S1`** → Phase A (`CLK`), **`S2`** → Phase B (`DT`), **`KEY`** → Push-button switch (`SW`), **`GND`** → Ground rail.
> - **`5V` pin (IMPORTANT):** **Connect to `3.3V`** (never `5V` and **do not leave floating**!). On 5-pin EC11 breakout PCBs, `S1`, `S2`, and `KEY` share on-board `10 kΩ` pull-up resistors tied to the `5V` pin; leaving it floating causes cross-talk between rotation and button press, while powering it from `3.3V` (any red `+` pin on the MCP23017) gives rock-solid `3.3V` logic.

| Encoder | Console Position | `S1` (Phase A) | `S2` (Phase B) | `KEY` (Push) | `GND` | `5V` (Pull-Up Rail) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **ENC 1** | Bottom Screen #1 (Left) | `MCP1 PA0` | `MCP1 PA1` | `MCP2 PA4` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 2** | Bottom Screen #2 | `MCP1 PA2` | `MCP1 PA3` | `MCP2 PA5` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 3** | Bottom Screen #3 | `MCP1 PA4` | `MCP1 PA5` | `MCP2 PA6` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 4** | Bottom Screen #4 (Right) | `MCP1 PA6` | `MCP1 PA7` | `MCP2 PA7` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 5** | Left 2×3 Matrix — Row 1 Left | `MCP1 PB0` | `MCP1 PB1` | `MCP2 PB0` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 6** | Left 2×3 Matrix — Row 1 Right | `MCP1 PB2` | `MCP1 PB3` | `MCP2 PB1` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 7** | Left 2×3 Matrix — Row 2 Left | `MCP1 PB4` | `MCP1 PB5` | `MCP2 PB2` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 8** | Left 2×3 Matrix — Row 2 Right | `MCP1 PB6` | `MCP1 PB7` | `MCP2 PB3` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 9** | Left 2×3 Matrix — Row 3 Left | `MCP2 PA0` | `MCP2 PA1` | `MCP2 PB4` | `GND` rail | **`3.3V`** (`MCP +`) |
| **ENC 10** | Left 2×3 Matrix — Row 3 Right | `MCP2 PA2` | `MCP2 PA3` | `MCP2 PB5` | `GND` rail | **`3.3V`** (`MCP +`) |

---

## 6. Optional 5 × HTTM Touch Buttons (P4-One v2 Only)

The 5 HTTM backlit capacitive touch modules (`PLAY`, `PAUSE`, `REC`, `MUTE`, `SHIFT`) are powered from `3.3V` / `GND` and connect their active-high `OUT` pins to 5 free Waveshare header GPIOs:

| Touch Button | Panel Position (Left → Right) | Recommended ESP32-P4 GPIO | Notes |
| :--- | :---: | :---: | :--- |
| **PLAY** | Slot 1 | `GPIO 4` | Active-high `3.3V` logic output |
| **PAUSE** | Slot 2 | `GPIO 5` | Active-high `3.3V` logic output |
| **REC** | Slot 3 | `GPIO 6` | Active-high `3.3V` logic output |
| **MUTE** | Slot 4 | `GPIO 20` | Active-high `3.3V` logic output |
| **SHIFT** | Slot 5 | `GPIO 21` | Active-high `3.3V` logic output |

---

## 7. Practical Wiring Tips
- **EC11 Pin Identification**: On 5-pin EC11 breakout PCBs labeled `5V`, `GND`, `KEY`, `S1`, `S2`: wire `S1` (Phase A), `S2` (Phase B), `KEY` (push switch), `GND`, and tie the `5V` pin to **`3.3V`** (never `5V` and never floating, so the on-board `10 kΩ` pull-ups don't cross-talk). On bare EC11 encoders, the 3-pin side middle pin is `GND` with outer pins `S1`/`S2`, and the 2-pin side is `KEY` + `GND`.
- **Gravity GND Bus**: Every `PAx` / `PBx` row on the DFRobot Gravity board has adjacent black `GND` pins — daisy-chain one shared `GND` bus across all 10 EC11 commons straight to any black `GND` pin on `MCP1` and `MCP2`.
- **Fader Filtering**: Add a `0.1 µF` ceramic capacitor from `GPIO 22` to `GND` and `GPIO 23` to `GND` right at the Waveshare header for rock-solid 12-bit ADC readings.
- **Dedicated I²C1 Bus Option**: If you ever want the MCP23017s isolated from the ES8311 + 7" Touch bus (`GPIO 7/8`), move both Gravity I²C cables to `GPIO 20` (`SDA`) and `GPIO 21` (`SCL`) on v1 (or `GPIO 24/25` on v2).
