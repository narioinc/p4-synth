---
sidebar_position: 1
title: Hardware Setup
---

# Hardware Setup — Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2)

P4-1 Synth is engineered specifically for the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2 / ESP32-P4 silicon v3.1+)**.

## Board Pinout & Subsystem Summary

| Subsystem | Pins / Hardware Configuration |
| :--- | :--- |
| **Main MCU** | **ESP32-P4** (Dual-core 400 MHz RISC-V HP cores, PIE 128-bit SIMD, 768 KB SRAM, 32 MB PSRAM, 16 MB Flash) |
| **Audio Codec (ES8311)** | I2C `SDA=GPIO7`, `SCL=GPIO8` (`0x18`); I2S `MCLK=GPIO13`, `SCLK=GPIO12`, `LRCK=GPIO10`, `DOUT=GPIO9`, `DIN=GPIO11`; Speaker PA `GPIO53`; **3.5 mm TRS Headphone Jack** |
| **USB-MIDI Host** | Yellow jumper on **`DEVICE`**; plug USB-MIDI controller into the **top USB-A port furthest from Ethernet** (routed through the onboard CH334 hub) |
| **P4 ↔ C6 SDIO Link** | 4-bit SDIO @ **10 MHz** (40 Mbps): `CLK=GPIO18`, `CMD=GPIO19`, `D0=GPIO14`, `D1=GPIO15`, `D2=GPIO16`, `D3=GPIO17`, C6 Reset `GPIO54` |
| **Wi-Fi 6 Co-processor** | Onboard **ESP32-C6** (8 MB Flash, dual OTA slots `ota_0`/`ota_1`, SoftAP `P4-1-Synth-Setup` → STA mDNS `http://p4-synth.local`) |
| **Console / Flashing** | USB-C (`UART` / `USB-Serial-JTAG`) on `/dev/ttyACM0` |
| **Display** | Virtual Display (`240×240 RGB565` over WebSocket) by default; optional physical MIPI-DSI or SPI LCDs plug into `p4_display_sink_t` |

## USB-MIDI Host on Rev 1.2 (CH334 Hub)

The Rev 1.2 board routes its stacked USB-A ports through an onboard **CH334 High-Speed USB hub** connected to the ESP32-P4 USB-HS OTG controller.

1. Set the yellow USB mode jumper to **`DEVICE`**.
2. Plug any class-compliant USB-MIDI 1.0 controller (verified live with the **Akai MPK Mini Mk4**) into the **top USB-A port furthest from the Ethernet jack**.
3. Internally, `sdk/layer1/midi/p4_usb_midi.c` configures the DWC2 USB-HS PHY into Full-Speed/Low-Speed hub mode (`usb_dwc_ll_hcfg_set_fsls_supp_only`) before powering the root port. This avoids High-Speed Transaction Translator stalls on the CH334 hub so Full-Speed class-compliant MIDI keyboards, pad controllers, and drum machines enumerate reliably.

## Audio Output & Ground-Loop Isolation

- **Headphones / Battery-powered monitors**: The onboard **ES8311** 3.5 mm headphone jack is clean and quiet.
- **Wall-powered / amplified speakers while USB-powered from a PC**: Connecting the 3.5 mm jack to an earth-grounded amplified speaker while powering the dev kit from a PC USB port can create a classic USB ground loop (audible noise floor / hiss). To eliminate it:
  - Power the ESP32-P4 from an **isolated 5 V USB wall adapter** or power bank, **or**
  - Insert an inexpensive **3.5 mm TRS audio ground-loop isolator** between the jack and the amplifier.

## Wi-Fi Provisioning & Flashing ESP32-C6

### 1. Provisioning Wi-Fi Credentials
- **SoftAP Captive Portal (No Cable Needed)**: On first boot (or when no saved STA network is reachable), the ESP32-C6 broadcasts an open Wi-Fi AP named **`P4-1-Synth-Setup`**. Connect to it, open `http://192.168.4.1`, enter your SSID & password, and click Save. The C6 stores credentials in NVS and reboots onto your LAN at **`http://p4-synth.local`**.
- **Serial Provisioning (One Command)**: While the P4 is connected over USB-C, send credentials directly over `/dev/ttyACM0` → P4 → SDIO → C6 NVS:
  ```bash
  python3 scripts/build.py set-wifi --port /dev/ttyACM0 --ssid "YourSSID" --pass "YourPass"
  ```

### 2. Updating ESP32-C6 Firmware
- **Normal Development (Wi-Fi OTA — Recommended)**: Once the C6 is on your Wi-Fi network, update the Web UI and C6 firmware wirelessly in ~10 seconds without touching any jumpers:
  ```bash
  python3 scripts/build.py ota-c6
  ```
- **Initial / Recovery Flash (P4 → C6 over SDIO)**: If the C6 has factory `esp-hosted` firmware or needs recovery, `scripts/build.py flash-c6-sdio` temporarily flashes `tools/c6-sdio-flasher` onto the P4, embeds the C6 bootloader/partition/app images, prompts you to short the **C6 BOOT + GND** header pins, programs the C6 over 4-bit SDIO (`GPIO14–19`, `RST=GPIO54`), and automatically restores the P4 synth firmware.
