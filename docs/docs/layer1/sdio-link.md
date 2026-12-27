---
sidebar_position: 11
title: 4-Bit SDIO Companion Link (p4_sdio_link.h)
---

# 4-Bit SDIO Companion Link (`p4_sdio_link.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_sdio_link.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sdio_link.h) • [`p4_link_proto.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/common/p4_link_proto.h)  
**Source**: [`sdk/layer1/net/p4_sdio_link.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/net/p4_sdio_link.c)

`p4_sdio_link` manages the onboard **4-bit SDIO bus** (`GPIO14–19`, `10 MHz` = 40 Mbps, `4096-byte` DMA frames, `GPIO54` C6 hardware reset) connecting ESP32-P4 to the onboard **ESP32-C6 Wi-Fi 6** co-processor.

---

## Display Compression & Band-Diff Math

A raw 240×240 RGB565 frame is `115,200` bytes. To hit **31–76 ms** full-screen refreshes and **`<5 ms`** incremental updates over Wi-Fi:
1. The framebuffer is divided into **30 horizontal bands** of `8` scanlines (`240 × 8 × 2 = 3,840` bytes each).
2. At **30 Hz**, each band is hashed with 32-bit **FNV-1a** (`offset = 2166136261`, `prime = 16777619`). Unchanged bands transmit **0 bytes**.
3. Changed bands are compressed with **PackBits Hybrid RLE** (`encoding = 2`): runs of `>= 2` identical RGB565 pixels emit `[0x80 | (run - 1), lo, hi]`; literal spans emit `[count - 1, px0..pxN]`. If compressed output exceeds raw size, it falls back cleanly to raw RGB565 (`encoding = 0`).

---

## Binary Framing Protocol (`p4_link_proto.h`)

Every SDIO packet begins with a 6-byte `p4_link_hdr_t` (`magic = 'P','4'`, `type`, `flags`, `len`):

| Opcode | Constant | Direction | Payload |
| :--- | :--- | :--- | :--- |
| `0x01` | `P4_LINK_MSG_TELEMETRY` | P4 → C6 (10 Hz) | `p4_link_telemetry_t` (DSP CPU%, peak L/R, xruns, USB-MIDI status) |
| `0x02` | `P4_LINK_MSG_FB_RECT` | P4 → C6 (30 Hz) | `p4_link_fb_rect_hdr_t` + PackBits RLE / RAW RGB565 pixels |
| `0x03` | `P4_LINK_MSG_SCHEMA` | P4 → C6 | UTF-8 JSON control surface schema |
| `0x04` | `P4_LINK_MSG_CTRL_SET` | Bidirectional | `p4_link_ctrl_set_t` (`ctrl_id`, `float value`) |
| `0x05` | `P4_LINK_MSG_KEY_EVENT` | C6 → P4 | `p4_link_key_event_t` (Web Piano / WebMIDI Note On/Off & CC) |
| `0x06` | `P4_LINK_MSG_LED_STATE` | P4 → C6 (30 Hz) | Compact JSON LED brightness updates |
| `0x07` | `P4_LINK_MSG_PING` | Bidirectional | Full schema + framebuffer + slot list sync trigger |
| `0x08` | `P4_LINK_MSG_LOG` | C6 → P4 | C6 Wi-Fi/IP diagnostic log line |
| `0x09` | `P4_LINK_MSG_SET_WIFI` | P4 → C6 | `p4_link_set_wifi_t` (saves Wi-Fi SSID/pass to C6 NVS) |
| `0x0A` | `P4_LINK_MSG_TOUCH_EVENT` | C6 → P4 | `p4_link_touch_event_t` (Virtual Display canvas pointer → `p4_touch`) |
| `0x0B` | `P4_LINK_MSG_SLOT_LIST` | P4 → C6 | JSON list of installed 3-slot OTA firmwares |
| `0x0C` | `P4_LINK_MSG_SLOT_SWITCH` | C6 → P4 | 1-byte target OTA slot index (`0..2`) |
| `0x0D` / `0x0E` | `P4_LINK_MSG_P4_OTA` / `ACK` | Bidirectional | Flow-controlled 2 KB wireless P4 firmware chunks + per-chunk ACK |

---

## Function-Level API Reference

### `p4_sdio_link_start()` & `p4_sdio_link_is_online()`
```c
esp_err_t p4_sdio_link_start(void);
bool      p4_sdio_link_is_online(void);
```
Registers the `virtual_web_c6` display sink in `p4_display`, pulses `GPIO54` to reset the ESP32-C6 cleanly, initializes 4-bit SDMMC Slot 1 + ESSL SDIO slave link, and spawns `p4_sdio_link` on Core 0 (priority 6).

### `p4_sdio_link_set_wifi()`
```c
bool p4_sdio_link_set_wifi(const char *ssid, const char *pass);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `ssid` / `pass` | `const char *` (max 32 / 64 chars) | Sends Wi-Fi credentials over SDIO to C6 NVS (used by serial `WIFI <ssid> <pass>` provisioning without needing the captive portal). |

### `p4_sdio_link_send_ctrl()`
```c
bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `ctrl_id` | `uint16_t` | Registered Layer 1 control ID to mirror to all connected browsers. |
| `value` | `float` (`0.0..1.0`) | Updated normalized value so physical knobs, touch XY drags, and USB-MIDI CCs move Web UI widgets live. |

### `p4_sdio_link_set_key_cb()`
```c
void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `cb` | `p4_sdio_key_cb_t` | Optional hook `(bool note_on, uint8_t channel, uint8_t note, float velocity, void *ctx)` invoked on incoming Web Piano / WebMIDI note events (used by Layer 2 `fm1_virt` to inject Web Piano notes into FM-1 USB-MIDI rings). |
| `ctx` | `void *` | Opaque user context pointer. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_sdio_link_start()` | Core 0 startup (`GPIO 14–19`, `GPIO 54`) | Allocates `4 KB` DMA buffers in internal SRAM and spawns `p4_sdio_link` on Core 0. When a physical 7" DSI screen is attached, Virtual Display streaming is automatically disabled to save Wi-Fi/SDIO bandwidth while keeping controls, telemetry, and OTA active. | Never touch `GPIO 14–19` or `GPIO 54` in custom hardware bindings; call `p4_sdio_link_start()` **after** `p4_display_init_native()` and `p4_controls_init()`. |
| `p4_sdio_link_send_ctrl()` | **Core 0 only** | Enqueues a `0x04` packet over 4-bit SDIO. Calling it at `500 Hz` from an unfiltered ADC or inside Core 1 will saturate the C6 WebSocket queue and cause sluggish browser sliders. | Call only when a control value changes by `>= 0.005` (`0.5%`), and skip calling when `src == P4_CTRL_SRC_WEBUI`. |
| `p4_sdio_link_set_wifi()` | Core 0 only | Writes credentials to C6 NVS and triggers a C6 Wi-Fi reconnect (`1–3 s` offline). | Call only on explicit user Wi-Fi provisioning commands. |
| `p4_sdio_link_set_key_cb()` | Core 0 (`p4_sdio_link` task) | Callback runs inside the SDIO RX task — blocking inside `cb` stalls inbound WebUI controls and OTA ACKs! | Only post a lock-free `p4_event_t` to Core 1 (or enqueue into a fast ring buffer) inside `cb`. |
