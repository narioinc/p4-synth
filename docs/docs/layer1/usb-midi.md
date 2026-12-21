---
sidebar_position: 8
title: USB-MIDI 1.0 Host (p4_usb_midi.h)
---

# Class-Compliant USB-MIDI 1.0 Host (`p4_usb_midi.h`)

`p4_usb_midi` implements a zero-configuration, class-compliant **USB-MIDI 1.0 Host** on the ESP32-P4 USB-HS OTG port, engineered specifically for the **Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2 CH334 hub**.

## Rev 1.2 Hardware Setup & CH334 FS-Hub Fix

1. Set the yellow USB mode jumper on the board to **`DEVICE`**.
2. Plug any class-compliant USB-MIDI 1.0 controller (verified live with the **Akai MPK Mini Mk4**) into the **top USB-A port furthest from the Ethernet jack**.
3. Internally, `p4_usb_midi.c` calls `usb_dwc_ll_hcfg_set_fsls_supp_only()` before powering the root port so the CH334 hub enumerates in Full-Speed mode — completely avoiding High-Speed Transaction Translator (TT) stalls on Full-Speed MIDI controllers.

---

## Data Types

### `p4_usb_midi_status_t`
```c
typedef struct {
    bool     connected;
    uint16_t vid;
    uint16_t pid;
    char     product_name[64]; /* e.g., "MPK mini IV" */
    uint32_t rx_packets;       /* Total 4-byte USB-MIDI packets decoded */
} p4_usb_midi_status_t;
```

### `p4_usb_midi_event_cb_t`
```c
typedef void (*p4_usb_midi_event_cb_t)(
    const p4_event_t *evt,
    const uint8_t raw_packet[4],
    void *user_ctx
);
```
Invoked on Core 0 for every decoded USB-MIDI 1.0 packet (in addition to automatic lock-free forwarding to Core 1 when `forward_to_audio == true`).

### `p4_usb_midi_config_t`
```c
typedef struct {
    bool forward_to_audio;          /* true = auto-post to p4_audio_post_event() */
    p4_usb_midi_event_cb_t event_cb;
    void *user_ctx;
} p4_usb_midi_config_t;

#define P4_USB_MIDI_CONFIG_DEFAULT() { \
    .forward_to_audio = true,          \
    .event_cb = NULL,                  \
    .user_ctx = NULL,                  \
}
```

---

## Function Reference

### `p4_usb_midi_start()`
```c
esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config);
```
Installs the ESP-IDF USB Host library with hub support, spawns the USB daemon and MIDI client tasks on Core 0, automatically claims the first `Audio / MIDIStreaming` (`Class=0x01, SubClass=0x03`) Bulk-IN endpoint, and handles hot-plug / disconnect seamlessly.

### `p4_usb_midi_get_status()`
```c
void p4_usb_midi_get_status(p4_usb_midi_status_t *out);
```
Copies the current connection state, VID/PID, USB product string, and packet counter.

---

## Supported USB-MIDI CIN Messages

| CIN | MIDI Message | Mapped `p4_event_t` |
| :--- | :--- | :--- |
| `0x08` | Note Off | `P4_EVT_NOTE_OFF` |
| `0x09` | Note On (`vel == 0` → Note Off) | `P4_EVT_NOTE_ON` / `P4_EVT_NOTE_OFF` |
| `0x0A` | Poly Aftertouch | `P4_EVT_POLY_AFTERTOUCH` |
| `0x0B` | Control Change | `P4_EVT_CC` |
| `0x0C` | Program Change | `P4_EVT_PROGRAM_CHANGE` |
| `0x0D` | Channel Pressure | `P4_EVT_CHANNEL_PRESSURE` |
| `0x0E` | Pitch Bend (14-bit) | `P4_EVT_PITCH_BEND` (`-1.0..+1.0`) |
| `0x0F` | Realtime (`F8`/`FA`/`FB`/`FC`) | `P4_EVT_CLOCK` / `START` / `CONTINUE` / `STOP` |

---

## USB-MIDI Output & SysEx (`p4_usb_midi.h`)

`p4_usb_midi` automatically claims the controller's Bulk-OUT endpoint (when present) for MIDI Clock, Transport, CC LED feedback, and SysEx:

| Function | Description |
| :--- | :--- |
| `esp_err_t p4_usb_midi_send_packet(const uint8_t pkt[4])` | Sends a raw 4-byte USB-MIDI 1.0 Event Packet. |
| `esp_err_t p4_usb_midi_send_note_on(ch, note, vel)` | Sends Note On (`0x90 \| ch`). |
| `esp_err_t p4_usb_midi_send_note_off(ch, note, vel)` | Sends Note Off (`0x80 \| ch`). |
| `esp_err_t p4_usb_midi_send_cc(ch, cc, value)` | Sends Control Change (`0xB0 \| ch`). |
| `esp_err_t p4_usb_midi_send_realtime(status_byte)` | Sends single-byte realtime (`0xF8` Clock, `0xFA` Start, `0xFC` Stop). |
| `esp_err_t p4_usb_midi_send_sysex(data, len)` | Automatically fragments arbitrary SysEx payloads into USB-MIDI CIN `0x04`–`0x07` packets. |

---

## Hardware TRS / DIN UART MIDI (`p4_uart_midi.h`)

**Header**: `sdk/layer1/include/p4synth/p4_uart_midi.h`  
**Source**: `sdk/layer1/midi/p4_uart_midi.c`

Adds standard **31,250-baud 8N1** hardware MIDI IN & OUT on any ESP32-P4 UART TX/RX pins, with full running-status decoding forwarded directly to Core 1 `p4_audio_post_event()`:

```c
p4_uart_midi_config_t trs = {
    .uart_num = UART_NUM_1,
    .tx_gpio = 20, .rx_gpio = 21,
    .forward_to_audio = true,
};
p4_uart_midi_start(&trs);
p4_uart_midi_send_clock();
```

