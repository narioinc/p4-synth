# P4-1 Synth Reference Hardware Carrier Board (Rev 1.0)

Build a complete tactile desktop synthesizer around the **~$30 Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2)** using standard off-the-shelf components and the drop-in [`p4_carrier_board.h`](./p4_carrier_board.h) header.

## Reserved Onboard Pins (Do Not Reuse)
| Onboard Peripheral | Waveshare Rev 1.2 GPIOs |
| :--- | :--- |
| ES8311 Audio Codec + NS4150B Speaker PA | `GPIO 7, 8, 9, 10, 11, 12, 13, 53` |
| ESP32-C6 Wi-Fi 6 (4-Bit SDIO + Reset) | `GPIO 14, 15, 16, 17, 18, 19, 54` |
| microSD Card (4-Bit SDMMC Slot 0) | `GPIO 39, 40, 41, 42, 43, 44` |
| USB Console UART0 | `GPIO 37, 38` |

## Carrier Board Pinout (`p4_carrier_board.h`)
| Subsystem | Pins | Layer 1 SDK Driver |
| :--- | :--- | :--- |
| **TRS Type-A MIDI IN/OUT** (`31,250` baud) | `TX = GPIO 20`, `RX = GPIO 21` (`UART1`) | `p4_uart_midi_start()` |
| **SPI ST7789 240×240 IPS LCD** (`40 MHz`) | `SCLK=22`, `MOSI=23`, `CS=24`, `DC=25`, `RST=26`, `BL=27` | `p4_display_attach_st7789()` |
| **Waveshare 4"/7" MIPI-DSI IPS + GT911 Touch** | Dedicated DSI ribbon + I2C0 (`GPIO 7/8`) | `p4_display_attach_esp_lcd_panel()` + `p4_touch_register_source()` |
| **2 × Quadrature Encoders + Push** | `ENC0: GPIO 2,3,4` • `ENC1: GPIO 5,6,28` | `P4_HW_ENCODER_GPIO` |
| **4 × Tactile Buttons** | `GPIO 29, 30, 31, 32` (active-low, internal pull-up) | `P4_HW_GPIO_BTN` |
| **4 × 10 kΩ Linear Pots / Faders** | `ADC1 CH0..CH3` (3.3V / GND / Wiper) | `P4_HW_ADC` |

## Bill of Materials (Approx. ~$18 Extra)
| Qty | Part | Approx. Cost |
| :--- | :--- | :--- |
| 1 | Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) | ~$30 |
| 1 | 1.3" or 1.54" 240×240 ST7789 IPS SPI LCD *(optional — Web UI works without it)* | ~$4 |
| 2 | EC11 Quadrature Rotary Encoders with Push Switch | ~$2 |
| 4 | 10 kΩ B10K Linear Potentiometers or Slide Faders | ~$3 |
| 4 | 6×6 mm Tactile Push Buttons | ~$1 |
| 2 | 3.5 mm TRS Stereo Jacks + 6N138 Optocoupler + 220 Ω / 10 kΩ resistors (TRS MIDI) | ~$4 |
| 1 | 2×20 Female Pin Header + Protoboard / Custom 2-Layer PCB | ~$4 |

## 3.5 mm TRS Type-A MIDI Wiring
- **MIDI OUT (`GPIO 20`)**: `3.3V → 10 Ω → Tip (Pin 5)`, `GPIO 20 → 33 Ω → Ring (Pin 4)`, `GND → Sleeve (Pin 2)`.
- **MIDI IN (`GPIO 21`)**: Standard 6N138 optocoupler isolation circuit powered from `3.3V`, output collector with `1 kΩ` pull-up wired to `GPIO 21`.
