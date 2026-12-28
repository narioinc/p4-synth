---
sidebar_position: 5
title: WebSocket Protocol (/ws)
---

# Real-Time WebSocket Protocol (`GET /ws`)

The `/ws` endpoint upgrades an HTTP connection to a full-duplex WebSocket used by the P4-1 Synth Web UI, custom browser controllers, and automation scripts.

- **URL**: `ws://p4-synth.local/ws` (or `ws://<device-ip>/ws`)
- **Max Concurrent Clients**: **4** (`MAX_WS_CLIENTS = 4`). Opening a 5th socket evicts slot `0`.
- **Low-Latency Tuning**: `TCP_NODELAY` is enabled on every client socket, and the C6 automatically switches Wi-Fi power-save to `WIFI_PS_NONE` while `ws_clients > 0` (reverting to `WIFI_PS_MIN_MODEM` when all clients disconnect).
- **Send Timeout**: 25 ms per frame (`SO_SNDTIMEO`); stalled clients are automatically dropped so they cannot block SDIO or other clients.
- **Max Incoming Frame Size**: **256 bytes** (larger frames from clients are ignored).
- **Endianness**: All binary multi-byte fields are **little-endian** (`u16_le`, `i16_le`, `f32_le`).

---

## Client → Synth (Binary Frames)

All client-to-synth commands are sent as **WebSocket Binary Frames** where byte `0` is the `p4_link_msg_type_t` opcode.

### `0x07` — `PING` (Sync Request)

Triggers an immediate push of cached telemetry, live control `schema`, `leds`, `slots`, and a full 240×240 virtual display refresh (when physical display mode is not active). Send this immediately upon `ws.onopen`.

| Byte Offset | Size | Type | Value / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x07` (`P4_LINK_MSG_PING`) |

---

### `0x04` — `CTRL_SET` (Set Knob / Fader / Button / Encoder)

Updates any registered Layer 1 / Layer 2 control by ID.

| Byte Offset | Size | Type | Value / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x04` (`P4_LINK_MSG_CTRL_SET`) |
| `1..2` | 2 B | `uint16_le` | `ctrl_id` — Control ID from the `schema` message. |
| `3..6` | 4 B | `float32_le` | `value` — Normalized value (`0.0`–`1.0` for faders/pots; `0.0`/`1.0` for buttons; delta steps for encoders). |

**Total length**: `7` bytes.

---

### `0x05` — `KEY_EVENT` (Note On/Off, CC, Pitch Bend)

Injects a MIDI/keyboard event directly into the P4 audio engine (Core 1 lock-free ring buffer).

| Byte Offset | Size | Type | Value / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x05` (`P4_LINK_MSG_KEY_EVENT`) |
| `1` | 1 B | `uint8` | `type`: `1` = `NOTE_ON`, `2` = `NOTE_OFF`, `3` = `MIDI_CC`, `4` = `PITCH_BEND` |
| `2` | 1 B | `uint8` | `channel` (`0`–`15`) |
| `3..4` | 2 B | `uint16_le` | `id` — MIDI note (`0`–`127`) for Note On/Off, or CC number (`0`–`127`) for CC. |
| `5..8` | 4 B | `float32_le` | `value` — Velocity (`0.0`–`1.0`), CC value (`0.0`–`1.0`), or Pitch Bend (`-1.0`–`+1.0`). |

**Total length**: `9` bytes.

---

### `0x0A` — `TOUCH_EVENT` (Virtual Display Touch Injection)

Injects touch/pointer input into the P4 touch subsystem (`P4_TOUCH_SRC_WEBUI`), allowing remote interaction with the 240×240 or 1280×720 synth UI.

| Byte Offset | Size | Type | Value / Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x0A` (`P4_LINK_MSG_TOUCH_EVENT`) |
| `1` | 1 B | `uint8` | `pointer_id` (`0`–`4` for multi-touch slots) |
| `2` | 1 B | `uint8` | `pressed`: `1` = touch down / move, `0` = touch release |
| `3..4` | 2 B | `int16_le` | `x` coordinate in display pixels |
| `5..6` | 2 B | `int16_le` | `y` coordinate in display pixels |
| `7..8` | 2 B | `uint16_le` | `pressure` (`0`–`4095`, normalized to `0.0`–`1.0` on P4) |

**Total length**: `9` bytes.

---

## Synth → Client (Text JSON Frames)

The C6 broadcasts JSON text frames to all connected WebSocket clients. Every JSON message carries a top-level `"type"` discriminator.

### `telem` — Real-Time DSP Telemetry

```json
{
  "type": "telem",
  "cpu": 18.45,
  "peak": 24.10,
  "pk_l": 0.42,
  "pk_r": 0.41,
  "xruns": 0,
  "midi_ok": 1,
  "disp_phys": 1,
  "midi_dev": "Arturia KeyStep 37"
}
```

| Field | Type | Description |
| :--- | :--- | :--- |
| `cpu` | `number` | Average Core 1 audio CPU load (`%`). |
| `peak` | `number` | Peak Core 1 audio CPU load (`%`). |
| `pk_l`, `pk_r` | `number` | Left/Right master output peak meter (`0.0`–`1.0+`). |
| `xruns` | `integer` | Cumulative audio underrun count. |
| `midi_ok` | `integer` | `1` if a USB-MIDI host device is connected, `0` otherwise. |
| `disp_phys` | `integer` | `1` if the physical 7" DSI display is active (virtual FB streaming paused), `0` if streaming virtual display frames. |
| `midi_dev` | `string` | Connected USB-MIDI device name (empty if none). |

---

### `schema` — Synth Control Surface Descriptor

Sent after `PING` and whenever a synth initializes its controls (up to 4096 bytes).

```json
{
  "type": "schema",
  "name": "P4-MARS-8",
  "mode": "modular",
  "controls": [
    {
      "id": 1,
      "t": "fader",
      "w": "slider",
      "g": "VCF",
      "l": "CUTOFF",
      "v": 0.65,
      "cc": 74,
      "hw": 1
    }
  ]
}
```

| Field | Type | Description |
| :--- | :--- | :--- |
| `name` | `string` | Active synth display name. |
| `mode` | `string` | Layout hint (e.g. `"fm1"`, `"nova"`, `"modular"`). |
| `controls[]` | `array` | Array of registered control descriptors. |
| `controls[].id` | `integer` | Unique control ID used in `CTRL_SET` / `CTRL_BATCH`. |
| `controls[].t` | `string` | Control type: `"fader"`, `"pot"`, `"encoder"`, `"pad"`, `"button"`, `"piano"`, or `"led"`. |
| `controls[].w` | `string` | UI widget hint: `"slider"`, `"knob"`, `"switch"`, `"button"`, `"encoder"`, `"pad"`, or `"led"`. |
| `controls[].g` | `string` | UI group/section name (defaults to `"Main"`). |
| `controls[].l` | `string` | Human-readable control label. |
| `controls[].v` | `number` | Current control value. |
| `controls[].cc` | `integer` *(optional)* | Mapped MIDI CC number (`0`–`127`), present if bound. |
| `controls[].note` | `integer` *(optional)* | Mapped MIDI note (`0`–`127`), present if bound. |
| `controls[].tg` | `integer` *(optional)* | Present as `1` if the button acts as a latch/toggle switch. |
| `controls[].hw` | `integer` *(optional)* | Present as `1` if bound to a physical hardware ADC/GPIO/MCP23017 pin. |

---

### `ctrl` — Single Control Value Update

Broadcast when a single control changes on the hardware surface or touchscreen.

```json
{
  "type": "ctrl",
  "id": 1,
  "v": 0.725
}
```

---

### `leds` — Button & Pad LED Brightness Matrix

Broadcast whenever LED brightness changes (up to 512 bytes).

```json
{
  "type": "leds",
  "m": [[10, 255], [11, 0], [12, 80]]
}
```

Each `[id, brightness]` tuple maps a `ctrl_id` to an 8-bit intensity (`0` = off, `1`–`127` = dim glow, `128`–`255` = lit).

---

## Synth → Client (Binary Frames)

High-rate updates are sent as **WebSocket Binary Frames** with byte `0` identifying the packet type.

### `0x02` — `FB_RECT` (Virtual Display Stripe)

Carries a dirty horizontal band of the 240×240 RGB565 virtual framebuffer.

| Byte Offset | Size | Type | Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x02` (`P4_LINK_MSG_FB_RECT`) |
| `1..2` | 2 B | `uint16_le` | `x` origin |
| `3..4` | 2 B | `uint16_le` | `y` origin |
| `5..6` | 2 B | `uint16_le` | `w` width in pixels |
| `7..8` | 2 B | `uint16_le` | `h` height in pixels |
| `9` | 1 B | `uint8` | `encoding`: `0` = raw RGB565 LE (`2 * w * h` bytes), `2` = PackBits Hybrid RLE |
| `10` | 1 B | `uint8` | `flags`: bit `0` (`0x01`) = `P4_FB_FLAG_FRAME_END` (final stripe of frame) |
| `11..` | var | `uint8[]` | Pixel payload (for `encoding == 2`: if `hdr & 0x80`, repeat `(hdr & 0x7F) + 2` copies of next 2-byte RGB565 pixel; else copy `(hdr & 0x7F) + 1` literal 2-byte pixels). |

---

### `0x0F` — `CTRL_BATCH` (Zero-JSON Multi-Control Update)

Bundles up to 128 simultaneous control changes into a single binary frame (e.g., when loading a preset).

| Byte Offset | Size | Type | Description |
| :--- | :--- | :--- | :--- |
| `0` | 1 B | `uint8` | `0x0F` (`P4_LINK_MSG_CTRL_BATCH`) |
| `1..2` | 2 B | `uint16_le` | `count` — number of control items following |
| `3..4` | 2 B | `uint16_le` | `reserved` (`0`) |
| `5 + 6*i` | 2 B | `uint16_le` | `item[i].ctrl_id` |
| `7 + 6*i` | 4 B | `float32_le` | `item[i].value` |

---

## JavaScript Client Example

```js
const ws = new WebSocket('ws://p4-synth.local/ws');
ws.binaryType = 'arraybuffer';

ws.onopen = () => {
  // 1. Request initial schema, telemetry, LEDs, and framebuffer sync
  ws.send(new Uint8Array([0x07]));

  // 2. Set control ID 1 (e.g. Cutoff) to 0.75
  const ctrl = new ArrayBuffer(7);
  const cv = new DataView(ctrl);
  cv.setUint8(0, 0x04);
  cv.setUint16(1, 1, true);
  cv.setFloat32(3, 0.75, true);
  ws.send(ctrl);

  // 3. Trigger Middle C (MIDI note 60) Note On, channel 0, velocity 0.9
  const noteOn = new ArrayBuffer(9);
  const nv = new DataView(noteOn);
  nv.setUint8(0, 0x05);
  nv.setUint8(1, 1);     // 1 = NOTE_ON, 2 = NOTE_OFF
  nv.setUint8(2, 0);     // channel 0
  nv.setUint16(3, 60, true);
  nv.setFloat32(5, 0.9, true);
  ws.send(noteOn);
};

ws.onmessage = (ev) => {
  if (typeof ev.data === 'string') {
    const msg = JSON.parse(ev.data);
    console.log('JSON:', msg.type, msg);
  } else {
    const dv = new DataView(ev.data);
    const opcode = dv.getUint8(0);
    if (opcode === 0x0F) {
      const count = dv.getUint16(1, true);
      for (let i = 0; i < count; i++) {
        const id = dv.getUint16(5 + i * 6, true);
        const val = dv.getFloat32(7 + i * 6, true);
        console.log(`Batch ctrl ${id} = ${val.toFixed(3)}`);
      }
    }
  }
};
```
