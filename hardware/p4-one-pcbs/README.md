# P4-One Modular PCB Kit (`hardware/p4-one-pcbs/`)

Drop-in, **zero-case-modification**, **100% DIY hand-solderable** 4-board PCB system for the **P4-One (v1 & v2)** desktop synthesizer console. Replaces ~55+ loose DuPont wires, DFRobot breakout boards, and inline power diodes with two flat `14-pin 1.0 mm` Type-A FFC cables and a low-profile Waveshare 40-pin HAT.

## Recorded Owner Decisions (2026-12-31)

| Date | Decision | Choice |
| :--- | :--- | :--- |
| 2026-12-31 | **Case Dimensions** | **0.00 mm changes** to `P4-One` STLs (`build_p4_synth_enclosure.py`, `build_front_bezel_left_v2.py`) |
| 2026-12-31 | **Assembly Style** | **100% DIY Hand-Solderable**: `0805` HandSolder passives, `SOIC-28W` `MCP23017-E/SO`, extended-pad (`0.56×1.90 mm`) `1.0 mm` 14-pin FFC (`p4_custom:FFC_1x14-1MP_P1.00mm_Horizontal_HandSolder`), THT `2.54 mm` sockets |
| 2026-12-31 | **EC11 Module Support** | Plug-on `1×5 2.54 mm` female sockets matching owner's `Ø23.75 mm` round-PCB EC11 module (`enclosure/EC11+STEP_with_pcb.step`). Physical rear-view (`6 o'clock` header) Left→Right pin order measured as: **`1:+3V3 (5V) | 2:KEY | 3:S2 | 4:S1 | 5:GND`** |
| 2026-12-31 | **Dual-Mode Faders** | Supports **both** pre-made 92 mm fader modules via 3-pin JST-PH headers (`J_FAD1/2` on `P4-CTRL-LEFT`) **and** bare THT Bourns `PTA6043` slide pots via `P4-FADER-DUAL` (with THT fader holes, 3-pin JST-PH headers, and optional wire-free `1×4` `8.5 mm` mezzanine header) |
| 2026-12-31 | **HAT Power Entry** | **2-pin JST-XH (`2.50 mm`) + SMD `SS54` (`5 A / 40 V` Schottky, `D_SMA-SMB_Universal_Handsoldering`)** feeding Waveshare `5V` (`Pins 2 & 4`) |
| 2026-12-31 | **Firmware Fader & HTTM Map** | Fixed to match current `p4-nova` config (`nova_ui.c`): **`FADER1 = GPIO 21` (`ADC1_CH5`, Header Pin 11)**, **`FADER2 = GPIO 22` (`ADC1_CH6`, Header Pin 12)**, **`HTTM_SHIFT = GPIO 23` (Header Pin 7)**; `PLAY=G4 (18)`, `PAUSE=G5 (16)`, `REC=G6 (15)`, `MUTE=G20 (13)` |
| 2026-12-31 | **Inter-Board Cables** | **Type-A (Same-Side Contacts) `14-pin 1.0 mm` FFC** cables (`~120 mm` `ENC-BOT ↔ CTRL-LEFT`, `~200 mm` `CTRL-LEFT ↔ WAVESHARE-HAT`). Because facing bottom-contact FFC sockets on `F.Cu` reverse pin numbers `1..14 ↔ 14..1` across an untwisted Type-A ribbon, mating connector pin assignments are explicitly mirrored so a standard Type-A ribbon plugs in flat with zero twist |
| 2027-01-02 | **1S LiPo BMS, Load-Sharing & Telemetry** | Dedicated 5th board **`p4_power_bms`** (`58.0 × 36.0 mm`, 100% DIY hand-solderable): USB-C 6P input → `TP4056` (`SOP-8`, 1A charger) + `AO3401A`/`SS54` hardware load-sharing power-path + `J_PWR_SW` main switch + `MT3608` 5V 2A boost (`+5V_OUT` → `p4_waveshare_hat J3`) + `INA219` (`SOIC-8`, `0x40`, `0.05 Ω` shunt, `+3V3` Qwiic `J4` → `p4_waveshare_hat J4`) + fallback `100k/100k` ADC divider & `CHRG#/STDBY#` header (`J6`). All peripherals remain strictly `+3V3` |

## Boards in This Folder (All 5 Fab-Ready — 0 DRC Errors, 0 Unrouted, 0 Parity)

| Project Folder | Board Size | Layer / Cu | Verification & Fab Status | Purpose |
| :--- | :--- | :---: | :--- | :--- |
| `p4_enc_bot/` | `118.0 × 15.0 mm` (`R2.5`) | 2L, `1.6 mm`, `1 oz` | **PASS** — `fab/p4_enc_bot_gerber.zip`, BOM, POS | Under-display backplane plugging onto `ENC 1..4` (`6 o'clock` `1×5` headers) → `14-pin FFC` (`J_BOT`) |
| `p4_fader_dual/` | `49.0 × 90.5 mm` (`R3.0`) | 2L, `1.6 mm`, `1 oz` | **PASS** — `fab/p4_fader_dual_gerber.zip`, BOM, POS | Dual-mode `Z = 10.0 mm` fader carrier: bare Bourns `PTA6043` THT holes + 2× JST-PH headers + `1×4` B2B mezzanine |
| `p4_waveshare_hat/` | `53.0 × 24.0 mm` (`R2.0`) | 2L, `1.6 mm`, `1 oz` | **PASS** — `fab/p4_waveshare_hat_gerber.zip`, BOM, POS | Waveshare ESP32-P4 40-pin GPIO HAT: `JST-XH` 5V entry + `SS54`, `G21/G22` RC ADC filters, `14-pin FFC`, 4-pin Qwiic I²C |
| `p4_ctrl_left/` | `58.0 × 94.0 mm` (`R3.0`) | 2L, `1.6 mm`, `1 oz` | **PASS** — `0 err / 0 unrouted / 0 parity / 1 GND` → `fab/p4_ctrl_left_gerber.zip` | Left 6× EC11 backplane (`ENC 5..10`) + `2× MCP23017-E/SO` + `J_BOT`/`J_HAT` FFC + `J_FAD1/2` + `J_HTTM` |
| `p4_power_bms/` | `58.0 × 36.0 mm` (`R2.0`) | 2L, `1.6 mm`, `1 oz` | **PASS** — `0 err / 0 unrouted / 0 parity / 1 GND` → `fab/p4_power_bms_gerber.zip` | 1S LiPo `TP4056` charger + `AO3401A`/`SS54` load-sharing + `MT3608` 5V boost + `INA219` I²C telemetry (`+3V3` Qwiic) |
