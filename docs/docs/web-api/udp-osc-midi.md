---
sidebar_position: 6
title: UDP OSC & RTP-MIDI
---

# UDP Network MIDI & OSC API

Alongside HTTP and WebSockets, the ESP32-C6 runs a dedicated UDP listener (`udp_net_midi_task`) on two standard studio ports, forwarding incoming **OSC** and **RTP-MIDI (AppleMIDI)** packets over 4-bit SDIO straight into the ESP32-P4 audio engine (`sdk/layer1/net/p4_net_midi.c`).

---

## OSC (UDP Port `9000`)

Send standard 4-byte-aligned **Open Sound Control (OSC 1.0)** UDP datagrams (up to **240 bytes** per packet) to `<device-ip>:9000` (or `p4-synth.local:9000`).

### Supported Argument Type Tags

| Type Tag | Wire Format | Conversion |
| :--- | :--- | :--- |
| `,f` | 32-bit IEEE 754 float (big-endian) | Passed directly as `float`. |
| `,i` | 32-bit signed integer (big-endian) | Cast to `float`. |

*(Other OSC type tags are ignored.)*

### Built-In OSC Address Routes

| OSC Address | Value Range | Behavior |
| :--- | :--- | :--- |
| `/p4/ctrl/<id>` | `0.0`–`1.0` (float) | Updates registered control `<id>` via `p4_ctrl_set_value(id, val, P4_CTRL_SRC_WEBUI)`. |
| `/p4/note/<midi_note>` | `> 0.001` = Note On, `<= 0.001` = Note Off | Posts `P4_EVT_NOTE_ON` / `P4_EVT_NOTE_OFF` on channel `0` for `<midi_note>` (`0`–`127`). Values `> 1.0` are automatically divided by `127.0` so both normalized `0..1` floats and raw `0..127` MIDI velocities work. |
| Any other `/...` path | float / int | Dispatched to the active synth's custom callback registered via `p4_net_midi_set_osc_cb()`. |

### Python OSC Example

```python
import socket, struct

def send_osc_float(host: str, addr: str, value: float, port: int = 9000):
    def pad4(b: bytes) -> bytes:
        b += b"\x00"
        return b + b"\x00" * ((4 - (len(b) % 4)) % 4)
    pkt = pad4(addr.encode()) + pad4(b",f") + struct.pack(">f", value)
    socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(pkt, (host, port))

# Set control 1 to 0.8 and trigger MIDI note 60
send_osc_float("p4-synth.local", "/p4/ctrl/1", 0.8)
send_osc_float("p4-synth.local", "/p4/note/60", 0.9)
```

---

## RTP-MIDI / AppleMIDI (UDP Port `5004`)

The ESP32-C6 listens on **UDP port `5004`** for **AppleMIDI** session invitations and **RFC 6295** RTP-MIDI packets, enabling zero-driver wireless MIDI from **macOS Audio MIDI Setup**, **iOS**, and **Windows (`rtpMIDI`)**.

### Automatic Session Handshake

When a host sends an AppleMIDI invitation (`0xFF 0xFF 'I' 'N'`, `>= 16` bytes) to port `5004`, the C6 automatically replies with an `0xFF 0xFF 'O' 'K'` packet advertising the peer name **`"P4-1-Synth"`**.

### Supported MIDI Messages

Standard RTP packets (version 2, `(byte[0] & 0xC0) == 0x80`, length `> 12` bytes) are stripped of their 12-byte RTP header and decoded on the P4:

| Status Byte | MIDI Message | P4 Audio Event |
| :--- | :--- | :--- |
| `0x9n` (`vel > 0`) | Note On | `P4_EVT_NOTE_ON` (channel `n`, note `0..127`, velocity `0.0..1.0`) |
| `0x8n` or `0x9n` (`vel == 0`) | Note Off | `P4_EVT_NOTE_OFF` (channel `n`, note `0..127`) |
| `0xBn` | Control Change (CC) | `P4_EVT_CC` + routed to `p4_controls_handle_midi_cc()` |
| `0xEn` | Pitch Bend (14-bit) | `P4_EVT_PITCH_BEND` (`-1.0` to `+1.0`) |

:::note Packet Size Limit
UDP datagrams up to **240 bytes** are forwarded over SDIO per packet (`pkt[2 + 240]` on C6), which easily covers real-time MIDI chords, CC sweeps, and OSC messages.
:::
