---
sidebar_position: 1
title: Web API Overview
---

# Web & Network API Overview

Every **P4-1 Synth** runs an embedded HTTP, WebSocket, and UDP server on its **ESP32-C6 Wi-Fi 6 coprocessor**, bridged to the **ESP32-P4** audio/DSP processor over a **4-bit SDIO link** (`P4_SDIO_BUF_SIZE = 4096` bytes).

Because the HTTP/WebSocket stack lives on the ESP32-C6, the API remains responsive even under heavy Core 1 DSP load, and supports wireless **multi-slot OTA flashing**, **microSD firmware management**, **real-time control & virtual display streaming**, and **UDP OSC / RTP-MIDI**.

---

## Base URLs & Network Discovery

| Mode | Address | Notes |
| :--- | :--- | :--- |
| **Wi-Fi STA (mDNS)** | `http://p4-synth.local` | Advertised via mDNS (`_http._tcp`, port `80`, instance `"P4-1 Synth"`). |
| **Wi-Fi STA (Direct IP)** | `http://<device-ip>` | Assigned by your router's DHCP server (printed on P4 serial console & settings screen). |
| **SoftAP Fallback** | `http://192.168.4.1` | Open AP `P4-1-Synth-Setup` (channel 1, max 4 clients) started automatically if STA connection fails after 10 retries / 15 s. |

:::tip Captive Portal Redirect
Any unknown HTTP path returns `302 Temporary Redirect` with `Location: /`, automatically opening the P4-1 Synth Web UI & Wi-Fi setup page on phones and laptops connected to `P4-1-Synth-Setup`.
:::

---

## Complete Endpoint Index

### HTTP REST Endpoints (Port `80`)

| Method | Path | Category | Summary |
| :--- | :--- | :--- | :--- |
| `GET` | `/` | [System & Wi-Fi](./system-and-wifi#get-) | Serves the gzip-compressed Web UI single-page application. |
| `GET` | `/api/status` | [System & Wi-Fi](./system-and-wifi#get-apistatus) | Live telemetry snapshot, WebSocket client count, and Wi-Fi status. |
| `POST` | `/api/wifi` | [System & Wi-Fi](./system-and-wifi#post-apiwifi) | Save Wi-Fi STA credentials to C6 NVS and reboot C6. |
| `POST` | `/api/reboot` | [System & Wi-Fi](./system-and-wifi#post-apireboot) | Cleanly blank the display and software-reboot the ESP32-P4. |
| `GET` | `/api/slots` | [OTA & Flash Slots](./ota-and-slots#get-apislots) | List the 3 in-flash P4 OTA partitions (`ota_0`..`ota_2`). |
| `POST` | `/api/slots/switch` | [OTA & Flash Slots](./ota-and-slots#post-apislotsswitch) | Switch active P4 boot slot (`0`, `1`, or `2`) and reboot P4. |
| `POST` | `/api/ota/p4` | [OTA & Flash Slots](./ota-and-slots#post-apiotap4) | Flash a raw ESP32-P4 `.bin` image into `ota_0`..`ota_2` (`?slot=&boot=`). |
| `POST` | `/api/ota/c6` | [OTA & Flash Slots](./ota-and-slots#post-apiotac6) | Flash a raw ESP32-C6 `.bin` image into the C6's next OTA slot and reboot C6. |
| `GET` | `/api/sd/firmwares` | [microSD Firmwares](./sdcard-firmwares#get-apisdfirmwares) | List validated ESP32-P4 `.bin` files in `/sdcard/firmwares/`. |
| `POST` | `/api/sd/boot` | [microSD Firmwares](./sdcard-firmwares#post-apisdboot) | Boot a `.bin` from `/sdcard/firmwares/` via hidden `sd_slot_a`/`sd_slot_b`. |
| `POST` | `/api/sd/upload` | [microSD Firmwares](./sdcard-firmwares#post-apisdupload) | Upload and validate a `.bin` into `/sdcard/firmwares/` (`?file=`). |
| `POST` | `/api/sd/delete` | [microSD Firmwares](./sdcard-firmwares#post-apisddelete) | Delete a `.bin` from `/sdcard/firmwares/` and return updated list. |

### Real-Time & Network MIDI Endpoints

| Protocol | Endpoint / Port | Category | Summary |
| :--- | :--- | :--- | :--- |
| **WebSocket** | `ws://<host>/ws` | [WebSocket Protocol](./websocket) | Bidirectional binary & JSON stream for controls, notes, touch, LEDs, telemetry, and 240×240 virtual display. |
| **UDP (OSC)** | Port `9000` | [UDP OSC & RTP-MIDI](./udp-osc-midi#osc-udp-port-9000) | Open Sound Control for `/p4/ctrl/<id>`, `/p4/note/<note>`, and custom synth routes. |
| **UDP (RTP-MIDI)** | Port `5004` | [UDP OSC & RTP-MIDI](./udp-osc-midi#rtp-midi--applemidi-udp-port-5004) | AppleMIDI session auto-accept + RFC 6295 MIDI Note/CC/Pitch Bend streaming. |

---

## General Conventions & Limits

- **Authentication**: None (designed for local LAN / SoftAP use). Do not expose port `80` directly to the public internet.
- **Content Types**:
  - JSON endpoints return `application/json` and accept minimal JSON request bodies.
  - Binary firmware uploads (`/api/ota/p4`, `/api/ota/c6`, `/api/sd/upload`) expect raw `.bin` bytes as the request body (`application/octet-stream` or `--data-binary @file.bin`) with an accurate `Content-Length` header.
- **Error Responses**: Failed requests return standard HTTP status codes (`400 Bad Request` or `500 Internal Server Error`) with a plain-text reason string from `httpd_resp_send_err()`.
- **Concurrency**:
  - Up to **4 concurrent WebSocket clients** (`MAX_WS_CLIENTS = 4`).
  - Only **one** firmware upload or OTA stream (`/api/ota/p4`, `/api/ota/c6`, `/api/sd/upload`) should run at a time; concurrent uploads share the SDIO OTA ACK semaphore.
- **`curl` Tip for Binary Uploads**: Always pass `-H "Expect:"` with `curl` when uploading `.bin` files so `curl` does not stall waiting for a `100-continue` response from ESP-IDF's `esp_http_server`.
