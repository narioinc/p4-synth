---
sidebar_position: 4
title: microSD Firmware Endpoints
---

# microSD Firmware Endpoints

P4-1 Synth can store dozens of synth firmwares on the microSD card under `/sdcard/firmwares/` and boot any of them into the hidden ping-pong flash partitions (`sd_slot_a` / `sd_slot_b`, i.e., `ota_3` / `ota_4`) **without overwriting or ejecting your 3 in-flash OTA slots (`ota_0`..`ota_2`)**.

If a requested `.bin` on microSD has a **SHA-256 match** with any image already in flash (`ota_0`..`ota_2`, `sd_slot_a`, `sd_slot_b`), the P4 boots it immediately with **zero flash writes**.

---

## Filename Security Rules

All microSD firmware endpoints enforce strict filename validation on both the C6 and P4:

- Must be **non-empty** and **< 48 characters** long.
- Must end with `.bin` (case-insensitive) on P4 validation.
- Must **not** contain `..`, `/`, or `\` (path traversal is rejected with `400 Bad Request`).

---

## `GET /api/sd/firmwares`

Triggers a live scan of `/sdcard/firmwares/` on the ESP32-P4 over SDIO (up to **600 ms** wait) and returns all validated ESP32-P4 `.bin` firmwares sorted alphabetically by filename.

### Parameters

None.

### Response (`200 OK`, `application/json`)

```json
{
  "mounted": true,
  "has_sd_slot": true,
  "dir": "/sdcard/firmwares",
  "firmwares": [
    {
      "file": "p4_disciple5.bin",
      "name": "p4_disciple5",
      "ver": "1.0.0",
      "size": 714288,
      "cached": -1,
      "running": false
    },
    {
      "file": "p4_mars8.bin",
      "name": "p4_mars8",
      "ver": "1.0.0",
      "size": 721904,
      "cached": 3,
      "running": true
    }
  ]
}
```

### Response Fields

| Field | Type | Description |
| :--- | :--- | :--- |
| `mounted` | `boolean` | `true` if the microSD card is mounted on the ESP32-P4. |
| `has_sd_slot` | `boolean` | `true` if the partition table contains at least one hidden SD slot (`sd_slot_a` / `sd_slot_b`). |
| `dir` | `string` | Scanned directory path (`"/sdcard/firmwares"`). |
| `firmwares` | `array` | List of valid ESP32-P4 `.bin` files that fit inside the hidden SD slot capacity. |
| `firmwares[].file` | `string` | Filename inside `/sdcard/firmwares/` (max 47 chars). |
| `firmwares[].name` | `string` | `esp_app_desc_t.project_name` parsed from the binary header. |
| `firmwares[].ver` | `string` | `esp_app_desc_t.version` parsed from the binary header. |
| `firmwares[].size` | `integer` | File size in bytes. |
| `firmwares[].cached` | `integer` | Flash slot index (`0`..`4`) if an identical SHA-256 image is already flashed (`0..2` = `ota_0..2`, `3` = `sd_slot_a`, `4` = `sd_slot_b`), or `-1` if not cached. |
| `firmwares[].running` | `boolean` | `true` if this exact firmware (by SHA-256) is currently executing on the P4. |

### Example

```bash
curl -s http://p4-synth.local/api/sd/firmwares | jq .
```

---

## `POST /api/sd/boot`

Loads and boots a firmware `.bin` from `/sdcard/firmwares/`.

- **Cache Hit**: If the binary's SHA-256 already exists in `ota_0..ota_2` or `sd_slot_a/b`, P4 switches boot partition and reboots immediately (0 flash writes).
- **Cache Miss**: P4 stops audio, blanks the 7" DSI display, streams the file into the inactive hidden slot (`sd_slot_a` or `sd_slot_b`), and reboots in a **single reboot** (12-second auto-rollback safety net applies).

### Request Body (`application/json`)

Maximum body length accepted is **127 bytes**.

| Field | Type | Required | Description |
| :--- | :--- | :--- | :--- |
| `file` | `string` | **Yes** | Filename inside `/sdcard/firmwares/` (e.g. `"p4_mars8.bin"`). No slashes or `..`. |

```json
{
  "file": "p4_mars8.bin"
}
```

### Responses

- **`200 OK`** (`application/json`):
  ```json
  {
    "ok": true,
    "loading": true
  }
  ```
- **`400 Bad Request`**:
  - `"Missing file"` — Empty or unreadable body.
  - `"Invalid firmware filename"` — Empty filename, contains `..` or `/`.

### Example

```bash
curl -X POST http://p4-synth.local/api/sd/boot \
  -H "Content-Type: application/json" \
  -d '{"file":"p4_mars8.bin"}'
```

---

## `POST /api/sd/upload`

Uploads a raw ESP32-P4 `.bin` firmware over Wi-Fi to `/sdcard/firmwares/<file>`.

The P4 buffers the incoming 3840-byte ACKed SDIO chunks in **PSRAM**, verifies the ESP32-P4 image magic (`0xE9`), chip ID (`ESP32-P4`), and `esp_app_desc_t` magic word **before** touching the microSD card, then writes atomically to a `.tmp` file and renames it into place (replacing any existing file with the same name).

### Query Parameters

| Parameter | Type | Required | Constraints | Description |
| :--- | :--- | :--- | :--- | :--- |
| `file` | `string` | **Yes** | `< 48` chars, `.bin`, no `/` or `..` | Target filename inside `/sdcard/firmwares/`. |

### Request Body

- **Content-Type**: `application/octet-stream` (raw compiled ESP32-P4 `.bin`).
- **Size Limits**: Strictly between **`289` bytes** and **`2,097,152` bytes (2 MB)** (also capped by the hidden `sd_slot_a` partition size, typically `0x1F0000` / ~1.98 MB).

### Responses

- **`200 OK`** (`application/json`):
  ```json
  {
    "ok": true,
    "saved": true
  }
  ```
- **`400 Bad Request`**:
  - `"Invalid P4 binary size for sd_slot"` — `Content-Length <= 288` or `> 2 MB`.
  - `"Missing or invalid ?file=name.bin"` — Missing `file` query parameter or invalid characters.
  - `"Uploaded .bin is not a valid ESP32-P4 firmware"` — Failed ESP32-P4 header/chip-ID validation or SD write/rename error at `END`.
- **`500 Internal Server Error`**:
  - `"SD upload begin failed (check SD card)"` — microSD not mounted, filename rejected by P4, or PSRAM allocation failed.
  - `"HTTP recv failed"` — TCP connection dropped mid-transfer (upload aborted cleanly).
  - `"SD write failed"` — SDIO chunk ACK timeout (15 s) or buffer overflow.

### Example

```bash
curl -X POST "http://p4-synth.local/api/sd/upload?file=p4_mars8.bin" \
  -H "Expect:" \
  --limit-rate 80k \
  --data-binary @dist/samples/p4_mars8.bin
```

:::tip Upload Reliability
Using `-H "Expect:"` avoids `100-continue` stalls, and `--limit-rate 80k` prevents Wi-Fi TCP socket exhaustion when uploading multiple large `.bin` files back-to-back over busy 2.4 GHz networks.
:::

---

## `POST /api/sd/delete`

Deletes a firmware `.bin` from `/sdcard/firmwares/` on the microSD card and waits up to **1500 ms** for the P4 to return the refreshed firmware directory JSON.

### Request Body (`application/json`)

Maximum body length accepted is **127 bytes**.

| Field | Type | Required | Description |
| :--- | :--- | :--- | :--- |
| `file` | `string` | **Yes** | Filename inside `/sdcard/firmwares/` to delete (no `/` or `..`). |

```json
{
  "file": "p4_mars8.bin"
}
```

### Responses

- **`200 OK`** (`application/json`): Returns the updated `/api/sd/firmwares` JSON object (`{"mounted":...,"has_sd_slot":...,"dir":...,"firmwares":[...]}`).
- **`400 Bad Request`**:
  - `"Missing file"` — Empty or unreadable body.
  - `"Invalid firmware filename"` — Empty filename, contains `..` or `/`.

### Example

```bash
curl -X POST http://p4-synth.local/api/sd/delete \
  -H "Content-Type: application/json" \
  -d '{"file":"p4_mars8.bin"}' | jq .
```
