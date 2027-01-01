# P4-Synth Opt-In Peripheral Driver Utils (`sdk/utils/`)

Modular, **strictly opt-in** ESP-IDF v6.x peripheral driver components for developers porting P4-Synth / Layer 1 applications to third-party ESP32-P4 hardware such as the **M5Stack Tab5** and the **Waveshare ESP32-P4-WIFI6-Touch-LCD-X** series.

> **Zero Overhead Guarantee:** None of the components in `sdk/utils/` are linked or compiled by `sdk/layer1`. A driver is only compiled when your project explicitly adds its directory to `EXTRA_COMPONENT_DIRS` and lists it in `REQUIRES`.

Every driver provides both:
- A lightweight **C API** (`driver/i2c_master.h`)
- A header-guarded **C++ RAII class** in `namespace p4::utils` (`#ifdef __cplusplus`)

---

## Available Utility Components

| Component (`sdk/utils/<name>`) | Chip / Peripheral | Target Boards | C++ Class |
| :--- | :--- | :--- | :--- |
| **`p4_util_es8311`** | ES8311 Audio Codec (`0x18`) + NS4150B Speaker PA | Waveshare P4-WIFI6-DEV-KIT + P4-Touch-LCD-X | `p4::utils::Es8311` |
| **`p4_util_mcp23017`** | MCP23017 16-bit I²C Expander + Mirrored `IA` IRQ (`0x20`–`0x27`) | Waveshare P4-WIFI6-DEV-KIT (P4-One) | `p4::utils::Mcp23017` |
| **`p4_util_ws_dsi_bl`** | Waveshare 7-DSI-TOUCH-A Companion MCU (`0x45` BL + Reset) | Waveshare P4-WIFI6-DEV-KIT + 7" DSI | `p4::utils::WsDsiBacklight` |
| **`p4_util_pi4ioe5v6408`** | PI4IOE5V6408 8-bit I²C GPIO Expander (`0x43`, `0x44`) | M5Stack Tab5 (dual) | `p4::utils::Pi4ioe5v6408` |
| **`p4_util_bmi270`** | BMI270 6-Axis IMU (`0x68`, `0x69`) + tilt-to-mod `[-1..+1]` | M5Stack Tab5 | `p4::utils::Bmi270` |
| **`p4_util_ina226`** | INA226 16-bit Voltage / Current / Power Monitor (`0x41`) | M5Stack Tab5 | `p4::utils::Ina226` |
| **`p4_util_rx8130`** | RX8130CE I²C Real-Time Clock (`0x32`) | M5Stack Tab5 | `p4::utils::Rx8130` |
| **`p4_util_es8388`** | ES8388 24-bit Stereo Audio Codec (`0x10`, `0x11`) | M5Stack Tab5 | `p4::utils::Es8388` |
| **`p4_util_es7210`** | ES7210 4-Channel I²S Audio ADC / Dual-Mic (`0x40`, `0x41`) | M5Stack Tab5 + Waveshare P4-Touch-LCD-X | `p4::utils::Es7210` |
| **`p4_util_gt9xx`** | Goodix GT911 / GT9271 Multi-Touch Helper (`0x5D` / `0x14`) | All 3 Board Families | `p4::utils::Gt9xx` |
| **`p4_util_boards`** | Header-only pinout & I²C presets (`p4_board_waveshare_p4_devkit.h`, `p4_board_tab5.h`, `p4_board_waveshare_p4_lcd.h`) | All 3 Board Families | Header-only |

---

## How to Opt In (Pick Only What You Need)

### 1. Project `CMakeLists.txt`
Add only the specific driver directories your board uses:

```cmake
set(EXTRA_COMPONENT_DIRS
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/layer1"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_boards"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_bmi270"
    "${CMAKE_CURRENT_LIST_DIR}/../../sdk/utils/p4_util_ina226"
)
```

### 2. Component `main/CMakeLists.txt`
```cmake
idf_component_register(
    SRCS "main.cpp"
    INCLUDE_DIRS "."
    REQUIRES layer1 p4_util_boards p4_util_bmi270 p4_util_ina226
)
```

### 3. Example Usage (C++ or C)

```cpp
#include "p4_board_tab5.h"
#include "p4_util_bmi270.h"
#include "p4_util_ina226.h"

void init_tab5_extras(i2c_master_bus_handle_t i2c_bus) {
    p4::utils::Bmi270 imu;
    if (imu.init(i2c_bus, TAB5_I2C_ADDR_BMI270) == ESP_OK) {
        p4_bmi270_sample_t s{};
        if (imu.read(s) == ESP_OK) {
            // Map board tilt directly to a synth filter or morph axis!
            float cutoff_mod = s.mod_x;
            (void)cutoff_mod;
        }
    }

    p4::utils::Ina226 power;
    if (power.init(i2c_bus, TAB5_I2C_ADDR_INA226, 0.005f) == ESP_OK) {
        p4_ina226_reading_t r{};
        power.read(r); // r.bus_voltage_v, r.current_ma, r.batt_pct_2s
    }
}
```
