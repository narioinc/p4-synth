---
sidebar_position: 3
title: OTA & Flash Slot Endpoints
---

# OTA & Flash Slot Endpoints

P4-1 Synth maintains **3 in-flash user OTA partitions** (`ota_0`, `ota_1`, `ota_2`, 3 MB each) on the ESP32-P4 plus dual OTA partitions on the ESP32-C6. Every P4 firmware image flashed via OTA is protected by Layer 1's mandatory **12-second auto-rollback safety net**: if a newly booted firmware crashes, panics, or triggers a watchdog reset within 12 seconds of boot, the bootloader automatically reverts to the last working slot.

---

## `GET /api/slots`

Returns the cached JSON list of the 3 in-flash ESP32-P4 OTA slots (`ota_0`, `ota_1`, `ota_2`).

### Parameters

None.

### Response (`200 OK`, `application/json`)

```json
{
  "slots": [
    {
      "idx": 0,
      "label": "ota_0",
      "name": "p4_synth_base",
      "ver": "1.0.0",
      "valid": true,
      "running": true
    },
    {
      "idx": 1,
      "label": "ota_1",
      "name": "p4_patch26",
      "ver": "1.0.0",
      "valid": true,
      "running": false
    },
    {
      "idx": 2,
      "label": "ota_2",
      "name": "(empty)",
      "ver": "",
      "valid": false,
      "running": false
    }
  ]
}
```

### Response Fields (`slots[]`)

| Field | Type | Description |
| :--- | :--- | :--- |
| `idx` | `integer` | Slot index: `0` (`ota_0`), `1` (`ota_1`), or `2` (`ota_2`). |
| `label` | `string` | Partition table label (up to 15 chars). |
| `name` | `string` | Firmware `esp_app_desc_t.project_name`, or `"(empty)"` if no valid image is installed. |
| `ver` | `string` | Firmware version string from `esp_app_desc_t.version` (empty if invalid). |
| `valid` | `boolean` | `true` if a valid ESP-IDF app descriptor magic word (`ESP_APP_DESC_MAGIC_WORD`) is present. |
| `running` | `boolean` | `true` if the ESP32-P4 is currently executing from this partition. *(All three will be `false` when booting a microSD firmware from hidden `sd_slot_a` or `sd_slot_b`.)* |

### Example

```bash
curl -s http://p4-synth.local/api/slots | jq .
```

---

## `POST /api/slots/switch`

Sets the ESP32-P4 boot partition to one of the 3 in-flash OTA slots (`0`, `1`, or `2`) and reboots the P4.

### Request Body (`application/json`)

Maximum body length accepted is **63 bytes**.

| Field | Type | Required | Allowed Values | Description |
| :--- | :--- | :--- | :--- | :--- |
| `slot` | `integer` | **Yes** | `0`, `1`, `2` | Target in-flash OTA partition index (`ota_0`, `ota_1`, `ota_2`). |

```json
{
  "slot": 1
}
```

### Responses

- **`200 OK`** (`application/json`):
  ```json
  {
    "ok": true,
    "switching": true
  }
  ```
- **`400 Bad Request`**:
  - `"Missing slot"` — Empty or unreadable request body.
  - `"Invalid slot (0..2)"` — `slot` is outside `0..2` or missing from JSON.

:::note Validation on P4
The C6 forwards the switch command asynchronously over SDIO. If the chosen slot is empty or corrupt (`valid: false`), the P4 logs a warning and refuses to reboot into it.
:::

### Example

```bash
curl -X POST http://p4-synth.local/api/slots/switch \
  -H "Content-Type: application/json" \
  -d '{"slot":1}'
```

---

## `POST /api/ota/p4`

Streams a raw ESP32-P4 application `.bin` image over HTTP → 4-bit SDIO (in 3840-byte ACKed chunks, 15 s per-chunk ACK timeout) into an in-flash P4 OTA partition (`ota_0`, `ota_1`, or `ota_2`).

### Query Parameters

| Parameter | Type | Required | Default | Allowed Values | Description |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `slot` | `integer` | No | `1` | `0`, `1`, `2` | Target in-flash OTA slot. If the requested slot is the **currently running** partition, the P4 automatically redirects the write to the next inactive OTA partition (`esp_ota_get_next_update_partition`) so the running image is never overwritten. |
| `boot` | `integer` | No | `1` | `0`, `1` | `1` (any non-zero integer): set the flashed partition as bootable and immediately reboot the P4 after verification. `0`: flash and verify only, keeping the current synth running. |

### Request Body

- **Content-Type**: `application/octet-stream` (raw compiled ESP32-P4 `.bin` file).
- **Size Limits**: Must be strictly greater than `0` bytes and at most **`3,145,728` bytes (3 MB)**.

### Responses

- **`200 OK`** (`application/json`):
  ```json
  {
    "ok": true,
    "flashed": true
  }
  ```
- **`400 Bad Request`**:
  - `"Invalid P4 binary size"` — `Content-Length <= 0` or `> 3 MB`.
- **`500 Internal Server Error`**:
  - `"P4 OTA begin failed"` — P4 rejected `BEGIN` (no available OTA slot or flash error).
  - `"HTTP recv failed"` — TCP connection dropped mid-stream (C6 sends `P4_OTA_CMD_ABORT` to P4).
  - `"P4 OTA write failed"` — SDIO ACK timeout (15 s) or flash write error.
  - `"P4 OTA end failed"` — Image validation (`esp_ota_end`) failed.

### Examples

```bash
# Flash p4_patch26.bin into slot 1 and boot it immediately
curl -X POST "http://p4-synth.local/api/ota/p4?slot=1&boot=1" \
  -H "Expect:" \
  --data-binary @dist/samples/p4_patch26.bin

# Stage p4_studio.bin into slot 2 without rebooting yet
curl -X POST "http://p4-synth.local/api/ota/p4?slot=2&boot=0" \
  -H "Expect:" \
  --data-binary @dist/samples/p4_studio.bin
```

---

## `POST /api/ota/c6`

Flashes a new **ESP32-C6 Wi-Fi coprocessor** firmware `.bin` (which also bundles the Web UI HTML) into the C6's next inactive OTA partition, verifies the image, sets it as the boot partition, and reboots the C6 after **500 ms**.

### Query Parameters

None.

### Request Body

- **Content-Type**: `application/octet-stream` (raw compiled `p4-synth-esp32c6.bin`).
- **Size Limits**: `Content-Length > 0` (must fit inside the C6's OTA partition).

### Responses

- **`200 OK`** (`application/json`):
  ```json
  {
    "ok": true,
    "rebooting": true
  }
  ```
- **`400 Bad Request`**:
  - `"Empty body"` — `Content-Length <= 0`.
- **`500 Internal Server Error`**:
  - `"No OTA partition"` — C6 partition table lacks a secondary OTA slot.
  - `"esp_ota_begin failed"` — Flash erase/begin error or binary too large for partition.
  - `"Recv failed"` — TCP connection dropped mid-upload (OTA aborted cleanly).
  - `"Write failed"` — Flash write error.
  - `"OTA verify failed"` — `esp_ota_end()` or `esp_ota_set_boot_partition()` failed.

### Example

```bash
curl -X POST http://p4-synth.local/api/ota/c6 \
  -H "Expect:" \
  --data-binary @dist/p4-synth-esp32c6.bin
```
