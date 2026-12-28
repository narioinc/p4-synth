---
sidebar_position: 2
title: System & Wi-Fi Endpoints
---

# System & Wi-Fi Endpoints

These endpoints serve the built-in Web UI, report system and DSP health, configure Wi-Fi credentials, and reboot the ESP32-P4.

---

## `GET /`

Serves the embedded, gzip-compressed P4-1 Synth Web UI single-page application bundled into the ESP32-C6 firmware.

### Response Headers

| Header | Value |
| :--- | :--- |
| `Content-Type` | `text/html; charset=utf-8` |
| `Content-Encoding` | `gzip` |
| `Cache-Control` | `no-cache` |

### Status Codes

- `200 OK` — Returns the compressed HTML bundle.

---

## `GET /api/status`

Returns a lightweight JSON snapshot of the latest ESP32-P4 DSP telemetry cached on the C6, WebSocket client count, and Wi-Fi connection diagnostics.

### Parameters

None.

### Response (`200 OK`, `application/json`)

```json
{
  "device": "p4-1-synth",
  "has_telem": true,
  "cpu": 18.45,
  "xruns": 0,
  "midi": "Arturia KeyStep 37",
  "schema_len": 1842,
  "ws_clients": 1,
  "tried_ssid": "StudioWiFi",
  "last_reason": 0
}
```

### Response Fields

| Field | Type | Description |
| :--- | :--- | :--- |
| `device` | `string` | Static device identifier: `"p4-1-synth"`. |
| `has_telem` | `boolean` | `true` once at least one `P4_LINK_MSG_TELEMETRY` packet has been received from the ESP32-P4 over SDIO. |
| `cpu` | `number` | Current Core 1 DSP audio load percentage (`0.00`–`100.00`). |
| `xruns` | `integer` | Cumulative audio buffer underrun counter since P4 boot. |
| `midi` | `string` | Connected USB-MIDI device product string, or `"none"` when no USB-MIDI controller is attached. |
| `schema_len` | `integer` | Byte length of the currently cached synth control schema JSON (`0` if no schema has been received yet). |
| `ws_clients` | `integer` | Number of active WebSocket connections on `/ws` (`0`–`4`). |
| `tried_ssid` | `string` | Last Wi-Fi STA SSID attempted during boot (empty string if none configured). |
| `last_reason` | `integer` | Last ESP-IDF `wifi_err_reason_t` disconnect reason code (`0` if never disconnected). |

### Example

```bash
curl -s http://p4-synth.local/api/status | jq .
```

---

## `POST /api/wifi`

Saves Wi-Fi STA credentials to the ESP32-C6 NVS namespace `wifi_cfg` and schedules a C6 reboot after **500 ms** so the radio reconnects to the new network.

### Request Body (`application/json`)

Maximum body length accepted by the server is **255 bytes**.

| Field | Type | Required | Constraints | Description |
| :--- | :--- | :--- | :--- | :--- |
| `ssid` | `string` | **Yes** | 1–32 chars | Target Wi-Fi network SSID. If empty or omitted, NVS is not modified (the C6 still reboots). |
| `pass` | `string` | No | 0–64 chars | WPA2/WPA3 passphrase. Omit or pass `""` for open networks. |

```json
{
  "ssid": "StudioWiFi",
  "pass": "supersecret"
}
```

### Response (`200 OK`, `application/json`)

```json
{
  "ok": true,
  "rebooting": true
}
```

:::note Behavior
- The ESP32-P4 continues running uninterrupted while the ESP32-C6 reboots.
- If the new credentials fail to connect after 10 retries (or 15 seconds), the C6 automatically falls back to SoftAP mode (`P4-1-Synth-Setup` at `http://192.168.4.1`).
:::

### Example

```bash
curl -X POST http://192.168.4.1/api/wifi \
  -H "Content-Type: application/json" \
  -d '{"ssid":"StudioWiFi","pass":"supersecret"}'
```

---

## `POST /api/reboot`

Requests a clean software reboot of the **ESP32-P4** over SDIO (`P4_LINK_MSG_SLOT_SWITCH` with command byte `0xFF`). The P4 blanks the 7" DSI display backlight cleanly before calling `esp_restart()`, avoiding visual artifacts on the LCD. The ESP32-C6 stays online.

### Parameters / Request Body

None.

### Response (`200 OK`, `application/json`)

```json
{
  "ok": true,
  "rebooting": true
}
```

### Example

```bash
curl -X POST http://p4-synth.local/api/reboot
```

---

## `404` Captive Portal Redirect

Any `GET` (or other HTTP request) to an unregistered URI triggers the captive portal error handler:

- **Status**: `302 Temporary Redirect`
- **Header**: `Location: /`
- **Body**: Empty
