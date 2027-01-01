---
sidebar_position: 4
title: P4-One Lite Wiring & Pinouts
---

# P4-One Lite — Wiring Diagram & Pinouts

Complete conflict-free wiring guide for the compact single-piece **P4-One Lite**: **4 × EC11 Rotary Encoders (with push-switches)** directly beneath the 7" touchscreen, **1 × DFRobot Gravity MCP23017 (`DFR0626`, `0x20`)**, **835156 5000 mAh LiPo + TP4056 + M19 Power Switch**, and **Waveshare 7" DSI Touch LCD Type A**.

Because **P4-One Lite** drops the 6-encoder matrix and 2 slide faders, **all 4 EC11 encoders (`A`, `B`, and `SW`) fit cleanly on a single `MCP23017` (`0x20`)** mounted right underneath them at the bottom-center of `RearConsole` — with **4 spare digital pins (`PB4..PB7`)** left over!

---

## 1. Power & Charging Wiring (`LiPo → TP4056 → M19 → Waveshare P4`)

```text
  [USB-C Charger Input (Left Wall)]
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

> **Logic Voltage Warning**: Power the **DFRobot MCP23017** (`+`) strictly from the Waveshare **`3.3V`** rail (never `5V`).

---

## 2. DFRobot Gravity MCP23017 (`DFR0626`) DIP Switch Setup

| Board | I²C Address | Address Bits (`A2, A1, A0`) | DIP Switch (`A2, A1, A0`) | Role |
| :--- | :---: | :---: | :---: | :--- |
| **MCP1** | `0x20` | `0, 0, 0` | `ON, ON, ON` | Quadrature `A/B` for **ENC 1 – ENC 4** (`PA0..PA7`) + Push-Switches (`PB0..PB3`) + `4` spare pins (`PB4..PB7`) |

> **Reading the 3-Position DIP Switch (`ON KE` vs `1 2 3`) — Active-Low on `DFR0626`:**
> - On the DFRobot Gravity `DFR0626` board, each DIP switch pulls its address pin (`A0`/`A1`/`A2`) to **GND (`0`)** when slid to **`ON`** (the side marked **`ON / KE`**), and leaves it pulled **HIGH (`1`)** when slid to **`1 2 3` (OFF)**.
> - **MCP1 (`0x20` = `0, 0, 0`):** slide all 3 switches (`A0`, `A1`, `A2`) toward the **`ON / KE`** side.

---

## 3. System Connection Diagram

```text
                WAVESHARE ESP32-P4-WIFI6-DEV-KIT (40-Pin Header)
  ┌─────────────────────────────────────────────────────────────────────┐
  │  3.3V   ─────────────────────────────────────────────► MCP1 (+)     │
  │  GND    ─────────────────────────────────────────────► MCP1 (-)     │
  │  GPIO 7 (I2C_SDA) ───────────────────────────────────► MCP1 D (SDA) │
  │  GPIO 8 (I2C_SCL) ───────────────────────────────────► MCP1 C (SCL) │
  │  GPIO 2 (INT1, optional) ────────────────────────────► MCP1 IA (IB=NC)│
  └─────────────────────────────────────────────────────────────────────┘
                                       │
                                       ▼
                 ┌───────────────────────────────────────────┐
                 │  DFRobot Gravity MCP23017 #1 (0x20)       │
                 │  Bottom-Center Bay (directly below EC11s) │
                 │  DIP: A2=0, A1=0, A0=0                    │
                 ├───────────────────────────────────────────┤
                 │  PA0, PA1 : ENC 1 (A, B)                  │
                 │  PA2, PA3 : ENC 2 (A, B)                  │
                 │  PA4, PA5 : ENC 3 (A, B)                  │
                 │  PA6, PA7 : ENC 4 (A, B)                  │
                 │  PB0..PB3 : ENC 1..4 (SW Push-Switches)   │
                 │  PB4..PB7 : 4 SPARE DIGITAL GPIO PINS     │
                 └───────────────────────────────────────────┘
```

---

## 4. Waveshare ESP32-P4 ↔ Bus & Display Pinout

| Waveshare ESP32-P4 Pin | Signal | Connects To | Notes |
| :--- | :--- | :--- | :--- |
| **3.3V** | Power | `MCP1 (+)` | **Strictly 3.3V** |
| **GND** | Ground | `MCP1 (-)` | Common ground bus |
| **GPIO 7** | `I2C_SDA` | `MCP1 D (SDA)` | Shared with ES8311 (`0x18`) & 7" DSI Touch (`0x5D`/`0x14`) |
| **GPIO 8** | `I2C_SCL` | `MCP1 C (SCL)` | `400 kHz` I²C fast mode |
| **GPIO 2** | `INT_MCP1` | `MCP1 IA` (`IOCON.MIRROR=1`, open-drain) | Optional interrupt-driven wake |
| **MIPI-DSI 15-pin FPC** | DSI + Touch + Power | Waveshare 7" DSI Touch LCD Type A | Single flat ribbon cable |
| **U.FL / IPEX** | `2.4 GHz` Wi-Fi RF | Bulkhead SMA-Female pigtail (Top-Rear Wall) | Keep bend radius `>= 9 mm` |

---

## 5. 4 × EC11 Rotary Encoder Pinout (`MCP1 @ 0x20`)

Enable internal `100 kΩ` pull-ups (`GPPUA = 0xFF`, `GPPUB = 0xFF`) — **no external pull-up resistors needed**. Because `MCP1` sits directly underneath the 4 encoders, `5–8 cm` jumper leads keep the interior super clean.

> **EC11 Breakout PCB Pinout (`5V`, `GND`, `KEY`, `S1`, `S2`):**
> - **`S1`** → Phase A (`CLK`), **`S2`** → Phase B (`DT`), **`KEY`** → Push-button switch (`SW`), **`GND`** → Ground rail.
> - **`5V` pin (IMPORTANT):** **Connect to `3.3V`** (never `5V` and **do not leave floating**!). On 5-pin EC11 breakout PCBs, `S1`, `S2`, and `KEY` share on-board `10 kΩ` pull-up resistors tied to the `5V` pin; leaving it floating causes cross-talk between rotation and button press, while powering it from `3.3V` (any red `+` pin on the MCP23017) gives rock-solid `3.3V` logic.

| Encoder | Screen Position (Left → Right) | `S1` (Phase A) | `S2` (Phase B) | `KEY` (Push) | `GND` | `5V` (Pull-Up Rail) |
| :--- | :---: | :--- | :--- | :--- | :--- | :--- |
| **ENC 1** | Encoder #1 (Far Left) | `MCP1 PA0` | `MCP1 PA1` | `MCP1 PB0` | `MCP1 GND` rail | **`3.3V`** (`MCP1 +`) |
| **ENC 2** | Encoder #2 (Center-Left) | `MCP1 PA2` | `MCP1 PA3` | `MCP1 PB1` | `MCP1 GND` rail | **`3.3V`** (`MCP1 +`) |
| **ENC 3** | Encoder #3 (Center-Right) | `MCP1 PA4` | `MCP1 PA5` | `MCP1 PB2` | `MCP1 GND` rail | **`3.3V`** (`MCP1 +`) |
| **ENC 4** | Encoder #4 (Far Right) | `MCP1 PA6` | `MCP1 PA7` | `MCP1 PB3` | `MCP1 GND` rail | **`3.3V`** (`MCP1 +`) |
| *(Spare)* | Optional Auxiliary Buttons / LEDs | — | — | `MCP1 PB4..PB7` | `MCP1 GND` rail | — |

---

## 6. Reserved Waveshare Rev 1.2 Pins (Do Not Reuse)

| Subsystem | Reserved GPIOs |
| :--- | :--- |
| **ES8311 Audio Codec + NS4150B Speaker PA** | `GPIO 7, 8` (shared I²C), `GPIO 9, 10, 11, 12, 13, 53` |
| **ESP32-C6 4-Bit SDIO Wi-Fi Link** | `GPIO 14, 15, 16, 17, 18, 19, 54` |
| **microSD 4-Bit SDMMC Slot 0** | `GPIO 39, 40, 41, 42, 43, 44` |
| **USB Console UART0** | `GPIO 37, 38` |
