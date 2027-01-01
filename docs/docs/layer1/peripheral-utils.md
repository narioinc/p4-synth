---
sidebar_position: 10
title: Opt-In Peripheral Utils (Tab5 & Waveshare)
---

# Opt-In Peripheral Driver Utils (`sdk/utils/`)

To make porting P4-Synth and Layer 1 applications to third-party ESP32-P4 development boards fast and painless, `sdk/utils/` ships **11 standalone, strictly opt-in ESP-IDF v6.x peripheral driver components** covering:
- **Waveshare ESP32-P4-WIFI6-DEV-KIT** (our P4-One reference board)
- **Waveshare ESP32-P4-WIFI6-Touch-LCD-X** series
- **M5Stack Tab5** (ESP32-P4 + ESP32-C6 IoT Terminal)

> **Zero Overhead Guarantee:** None of the components under `sdk/utils/` are compiled or linked into `sdk/layer1`. A driver is only compiled when your firmware explicitly adds its folder to `EXTRA_COMPONENT_DIRS` and lists it in `REQUIRES`.

Every driver exposes both:
- A lightweight **C API** built on ESP-IDF's `driver/i2c_master.h`
- A header-guarded **C++ RAII class** in `namespace p4::utils` (`#ifdef __cplusplus`)

---

## Component Directory

| Component (`sdk/utils/<name>`) | Chip / Peripheral | Target Boards | C Header & C++ Class |
| :--- | :--- | :--- | :--- |
| **`p4_util_es8311`** | ES8311 Audio Codec (`0x18`) + NS4150B Speaker PA | Waveshare P4-WIFI6-DEV-KIT & P4-Touch-LCD-X | `p4_util_es8311.h` / `p4::utils::Es8311` |
| **`p4_util_mcp23017`** | MCP23017 16-bit I²C Expander + Mirrored `IA` IRQ (`0x20`–`0x27`) | Waveshare P4-WIFI6-DEV-KIT (P4-One) | `p4_util_mcp23017.h` / `p4::utils::Mcp23017` |
| **`p4_util_ws_dsi_bl`** | Waveshare 7-DSI-TOUCH-A Companion MCU (`0x45`: BL + Reset) | Waveshare P4-WIFI6-DEV-KIT + 7" DSI | `p4_util_ws_dsi_bl.h` / `p4::utils::WsDsiBacklight` |
| **`p4_util_pi4ioe5v6408`** | PI4IOE5V6408 8-bit I²C GPIO Expander (`0x43`, `0x44`) | M5Stack Tab5 (dual expanders) | `p4_util_pi4ioe5v6408.h` / `p4::utils::Pi4ioe5v6408` |
| **`p4_util_bmi270`** | BMI270 6-Axis IMU (`0x68`, `0x69`) + normalized tilt `mod_x`/`mod_y` | M5Stack Tab5 | `p4_util_bmi270.h` / `p4::utils::Bmi270` |
| **`p4_util_ina226`** | INA226 16-bit Bus Voltage / Current / Power Monitor (`0x41`) | M5Stack Tab5 | `p4_util_ina226.h` / `p4::utils::Ina226` |
| **`p4_util_rx8130`** | Epson RX8130CE I²C Real-Time Clock (`0x32`) | M5Stack Tab5 | `p4_util_rx8130.h` / `p4::utils::Rx8130` |
| **`p4_util_es8388`** | Everest ES8388 24-bit Stereo Audio Codec (`0x10`, `0x11`) | M5Stack Tab5 | `p4_util_es8388.h` / `p4::utils::Es8388` |
| **`p4_util_es7210`** | Everest ES7210 4-Ch I²S Audio ADC / Dual-Mic (`0x40`, `0x41`) | M5Stack Tab5 + Waveshare P4-Touch-LCD-X | `p4_util_es7210.h` / `p4::utils::Es7210` |
| **`p4_util_gt9xx`** | Goodix GT911 / GT9271 Multi-Touch Helper (`0x5D` / `0x14`) | All 3 Board Families | `p4_util_gt9xx.h` / `p4::utils::Gt9xx` |
| **`p4_util_boards`** | Header-only pinout & I²C address presets | All 3 Board Families | `p4_board_waveshare_p4_devkit.h`, `p4_board_waveshare_p4_lcd.h`, `p4_board_tab5.h` |

---

## Opting In from Your Project

### 1. Root `CMakeLists.txt`
List **only** the utility components your board requires:

```cmake
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/layer1"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_boards"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_bmi270"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_ina226"
)
```

### 2. `main/CMakeLists.txt`
```cmake
idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES layer1 p4_util_boards p4_util_bmi270 p4_util_ina226
)
```

---

## API Reference & Usage

### `p4_util_pi4ioe5v6408` — 8-Bit I²C GPIO Expander (M5Stack Tab5)
- `p4_pi4ioe_init(ctx, bus, i2c_addr, clk_hz)` — attaches to `0x43` (`P4_PI4IOE_ADDR_LOW`) or `0x44` (`P4_PI4IOE_ADDR_HIGH`) and syncs direction/output/pull caches.
- `p4_pi4ioe_set_direction(ctx, pin, is_output)` — configures pin `0..7` (automatically clears High-Z when set as output).
- `p4_pi4ioe_set_pull(ctx, pin, enable, pull_up)` — enables/disables internal pull-up or pull-down.
- `p4_pi4ioe_write_pin(ctx, pin, level)` / `p4_pi4ioe_read_pin(ctx, pin, &level)` / `p4_pi4ioe_read_port(ctx, &mask)`.

### `p4_util_bmi270` — 6-Axis IMU + Synth Tilt Modulation (M5Stack Tab5)
- `p4_bmi270_init(ctx, bus, i2c_addr, clk_hz)` — verifies chip ID `0x24`, configures `±4g` accel (`100 Hz`) and `±500 dps` gyro (`200 Hz`).
- `p4_bmi270_read(ctx, &sample)` — fills `ax_g/ay_g/az_g`, `gx_dps/gy_dps/gz_dps`, `pitch_deg`, `roll_deg`, plus normalized `mod_x`/`mod_y` in `[-1.0 .. +1.0]` (`±45°`) ready to map straight into a synth filter or morph axis.

### `p4_util_ina226` — Battery Voltage, Current & Power Monitor (M5Stack Tab5)
- `p4_ina226_init(ctx, bus, i2c_addr, shunt_ohms, clk_hz)` — verifies TI Manufacturer ID `0x5449` and enables continuous 16-sample averaging (`TAB5` uses `0x41`, `0.005 Ω` shunt).
- `p4_ina226_read(ctx, &reading)` — returns `bus_voltage_v`, `shunt_mv`, `current_ma`, `power_mw`, and estimated 2S NP-F550 battery percentage (`batt_pct_2s`).

### `p4_util_rx8130` — Real-Time Clock (M5Stack Tab5)
- `p4_rx8130_init(ctx, bus, clk_hz)` — attaches to `0x32` and clears `STOP` bit.
- `p4_rx8130_get_time(ctx, &t)` / `p4_rx8130_set_time(ctx, &t)` — BCD-converted `year (2000..2099)`, `month`, `day`, `weekday`, `hour`, `minute`, `second`.

### `p4_util_es8388` & `p4_util_es8311` — Stereo Audio Codecs
- **ES8388 (`0x10`, Tab5)**: `p4_es8388_init`, `p4_es8388_set_volume(pct)`, `p4_es8388_set_mute(mute)` — 16-bit I²S slave DAC to `LOUT1/ROUT1` + `LOUT2/ROUT2`.
- **ES8311 (`0x18`, Waveshare)**: `p4_es8311_init(ctx, bus, addr, pa_gpio, clk_hz)`, `p4_es8311_set_volume(pct)`, `p4_es8311_set_mute(mute)`, `p4_es8311_set_pa(enable)` — includes NS4150B speaker PA GPIO (`GPIO 53`) control.

### `p4_util_es7210` — 4-Channel I²S Audio ADC / Dual-Mic Front-End
- `p4_es7210_init(ctx, bus, i2c_addr, mic_gain, clk_hz)` — configures 16-bit I²S slave dual-mic capture (`MIC1`/`MIC2`, `2.87 V` bias, HPF enabled).
- `p4_es7210_set_mic_gain(ctx, mic_mask, gain)` (`0 dB` .. `36 dB`) and `p4_es7210_set_mute(ctx, mute)`.

### `p4_util_mcp23017` — 16-Bit I²C Expander with Mirrored `IA` Interrupts
- `p4_mcp23017_init`, `p4_mcp23017_config_inputs(ctx, dir_mask, pullup_mask)`.
- `p4_mcp23017_enable_mirrored_irq(ctx, int_mask, open_drain)` — sets `IOCON.MIRROR = 1` (ORs Port A + Port B onto `IA`) + optional open-drain active-low (`ODR = 1`) and clears any latched interrupt.
- `p4_mcp23017_read_gpio(ctx, &ab)` / `p4_mcp23017_write_gpio(ctx, ab)` — single 2-byte I²C burst for all 16 pins.

### `p4_util_ws_dsi_bl` & `p4_util_gt9xx` — Display Backlight & Multi-Touch
- **Waveshare 7-DSI-TOUCH-A MCU (`0x45`)**: `p4_ws_dsi_bl_init`, `p4_ws_dsi_bl_reset_panel` (`0x85`/`0x86`), `p4_ws_dsi_bl_set_brightness(pct)` (`0x96`).
- **Goodix GT911 / GT9271**: `p4_gt9xx_init` (auto-probes `0x5D` then `0x14`, reads `product_id`, `max_x`, `max_y`), `p4_gt9xx_read_points(ctx, pts, max_pts, &count)`.
