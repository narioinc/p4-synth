---
sidebar_position: 10
title: C6 SDIO Link & Virtual Display (p4_sdio_link.h)
---

# ESP32-C6 4-Bit SDIO Link (`p4_sdio_link.h`)

`p4_sdio_link` manages the **4-bit SDIO Host transport** (`SDMMC_HOST_SLOT_1`, `GPIO14–19`, `RST=GPIO54`, **10 MHz / 40 Mbps**, `4096`-byte frames) connecting the ESP32-P4 to the onboard ESP32-C6 Wi-Fi 6 Web UI co-processor.

## What `p4_sdio_link_start()` Automates
1. Resets the ESP32-C6 cleanly via `GPIO54` and initializes the 4-bit ESSL SDIO slave link.
2. Registers the `"virtual_web_c6"` sink into `p4_display`.
3. Runs `p4_sdio_link` on Core 0 (priority 6):
   - **RX-First Interleaving**: Drains up to 8 incoming Web UI packets (buttons, knobs, encoders, virtual piano keys, PING) before sending display packets.
   - **30 Hz Display & LED Harvest**: Computes 32-bit FNV-1a hashes on 30 horizontal 8-row bands, packs up to 16 changed bands per 4 KB packet using **PackBits Hybrid RLE (`encoding = 2`)**, and broadcasts LED changes (`{"type":"leds",...}`).
   - **10 Hz Telemetry**: Streams Core 1 DSP CPU load, peak meters, xruns, and USB-MIDI device name to the Web UI header.

---

## Function Reference

### `p4_sdio_link_start()`
```c
esp_err_t p4_sdio_link_start(void);
```
Registers the Virtual Display sink and spawns `p4_sdio_link` on Core 0.

### `p4_sdio_link_is_online()`
```c
bool p4_sdio_link_is_online(void);
```
Returns `true` when the 4-bit SDIO session with the ESP32-C6 is active.

### `p4_sdio_link_set_wifi()`
```c
bool p4_sdio_link_set_wifi(const char *ssid, const char *pass);
```
Sends Wi-Fi credentials over SDIO (`P4_LINK_MSG_SET_WIFI`) to the ESP32-C6, which saves them in NVS and reboots onto the new network (`http://p4-synth.local`).

### `p4_sdio_link_send_ctrl()`
```c
bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value);
```
Mirrors a control value updated from physical hardware or USB-MIDI back to all connected browser Web UI clients.

### `p4_sdio_link_set_key_cb()`
```c
typedef void (*p4_sdio_key_cb_t)(bool note_on, uint8_t channel, uint8_t note, float velocity, void *ctx);
void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx);
```
Optional callback for incoming Web UI piano/pad key events (used by Layer 2 `fm1_virt` to mirror Web Piano notes into the FM-1 USB-MIDI RX ring). Note: `p4_sdio_link` **already posts Web UI key events directly to `p4_audio_post_event()`**, so native Layer 1 synths do not need to re-post them.
