---
sidebar_position: 3
title: SDIO Transport & Web UI Pipeline
---

# SDIO Transport & Web UI Pipeline

P4-1 Synth streams a live **240×240 RGB565 Virtual Display**, **interactive control surface**, **firmware LED states**, and **real-time DSP telemetry** from ESP32-P4 → ESP32-C6 → Browser at **~30 FPS** with **< 90 ms full-screen refresh** (as fast as **31 ms** on JIANT FM) and **0 SDIO errors**.

## 4-Bit SDIO Framing (`sdk/common/p4_link_proto.h`)

The ESP32-P4 (SDIO Host, Slot 1) and ESP32-C6 (SDIO Slave) communicate over 4-bit SDIO at **10 MHz** (40 Mbps raw bandwidth, chosen for high signal-integrity margin during concurrent C6 Wi-Fi TX).

- **Packet Buffer Size**: `P4_SDIO_BUF_SIZE = 4096` bytes.
- **Header (`p4_link_hdr_t`, 6 bytes)**: `[magic0=0x50][magic1=0x34][type:u8][flags:u8][len:u16_le]`.
- **C6 Immediate DMA Recycling**: `sdio_slave_rx_task` copies the incoming packet and calls `sdio_slave_recv_load_buf(hdl)` **before** touching LwIP/WebSockets (`SDIO_RX_BUFS = 14`), preventing SDIO `0x107` host timeouts under heavy Wi-Fi traffic.
- **P4 RX-First Interleaving**: On every tick of `sdio_link_task`, the P4 drains up to 8 incoming C6 packets (button presses, encoder turns, virtual piano notes, pings) **before** sending outbound display stripes, guaranteeing responsive controls even during full-screen redraws.

### Message Types

| Opcode | Name | Direction | Payload |
| :--- | :--- | :--- | :--- |
| `0x01` | `P4_LINK_MSG_TELEMETRY` | P4 → C6 → WS (JSON) | DSP CPU load/peak, L/R peak meters, xruns, sample rate, USB-MIDI device name |
| `0x02` | `P4_LINK_MSG_FB_RECT` | P4 → C6 → WS (Binary) | `[x:u16][y:u16][w:u16][h:u16][encoding:u8][rsv:u8]` + compressed pixel data |
| `0x03` | `P4_LINK_MSG_SCHEMA` | P4 → C6 → WS (JSON) | Control surface descriptor (`name`, `mode`, array of `controls`) |
| `0x04` | `P4_LINK_MSG_CTRL_SET` | Bidirectional | `[ctrl_id:u16][value:f32]` (knob/slider/button/encoder value) |
| `0x05` | `P4_LINK_MSG_KEY_EVENT` | WS → C6 → P4 | `[type:u8 (1=on,2=off)][ch:u8][note:u16][velocity:f32]` |
| `0x06` | `P4_LINK_MSG_SET_WIFI` | P4 → C6 | `[ssid:char[33]][pass:char[65]]` (serial Wi-Fi provisioning) |
| `0x07` | `P4_LINK_MSG_PING` | WS → C6 → P4 | Triggers immediate schema + LED state + full 240×240 framebuffer sync |
| `0x08` | `P4_LINK_MSG_LOG` | C6 → P4 | Diagnostic log string forwarded to P4 console |
| `0x09` | `P4_LINK_MSG_LED_STATE` | P4 → C6 → WS (JSON) | `{"type":"leds","m":[[id,brightness],...]}` (0=off, 1–127=glow, 128–255=lit) |

## Virtual Display Compression Pipeline

Raw 240×240 RGB565 frames are **115.2 KB** — too large to blast raw at 30 FPS over embedded Wi-Fi. P4-1 Synth uses a 4-stage pipeline:

### Stage 1: 30-Band FNV-1a Dirty Diffing (P4)
The 240-pixel-tall framebuffer is divided into **30 horizontal bands of 8 rows each** (`FB_BAND_H = 8`). On every 33 ms display harvest, `stream_fb_stripes()` computes a 32-bit FNV-1a hash of each dirty band. Unchanged bands transmit **0 bytes**.

### Stage 2: PackBits Hybrid RLE (`encoding = 2`, P4)
Up to **16 consecutive changed bands** are packed into a single 4 KB SDIO packet using PackBits Hybrid RLE:
- **`hdr & 0x80 != 0` (Repeat Run)**: Repeat `(hdr & 0x7F) + 2` copies (2–129 pixels) of the next 2-byte `rgb565_le` pixel (**3 bytes total**).
- **`hdr & 0x80 == 0` (Literal Run)**: Copy `(hdr & 0x7F) + 1` raw `rgb565_le` pixels (**`1 + 2*N` bytes**, eliminating the 1.5× expansion of naive RLE on anti-aliased text and icons).
- Automatic fallback to `encoding = 0` (raw RGB565) if a band is completely incompressible.

**Measured Compression**:
- **SLOOP 1** full 240×240 screen: **14.7 KB** in 5 packets (**7.8× smaller**).
- **JIANT FM v10.9.28** full 240×240 screen: **13.5 KB** in 5 packets (**8.5× smaller**, delivered in **31.1 ms**).

### Stage 3: Low-Latency Wi-Fi WebSocket Delivery (C6)
- `TCP_NODELAY` is enabled on every WebSocket file descriptor (`ws_add_client`) to prevent 40–200 ms Nagle delayed-ACK stalls.
- `esp_wifi_set_ps(WIFI_PS_NONE)` disables modem sleep when connected to STA, eliminating 100–300 ms DTIM beacon jitter.
- A shared `s_ws_tx_mux` mutex serializes synchronous `httpd_ws_send_frame()` (on PING) and asynchronous `httpd_ws_send_frame_async()` (from `sdio_slave_rx_task`) so binary frames never interleave into text frames.

### Stage 4: 64K LUT + `requestAnimationFrame` Canvas Paint (Browser)
- At page load, `webui/src/main.ts` builds a 65,536-entry `Uint32Array` (`RGB565_LUT`) mapping every 16-bit RGB565 value directly to little-endian `0xFFBBGGRR`.
- Repeat runs decode with a single `imgU32.fill(rgba, start, end)`.
- Incoming `FB_RECT` packets accumulate a dirty bounding box `(dirtyX0, dirtyY0, dirtyX1, dirtyY1)` and flush a single `ctx.putImageData(imgData, 0, 0, dx0, dy0, dx1 - dx0, dy1 - dy0)` inside `requestAnimationFrame()`.
