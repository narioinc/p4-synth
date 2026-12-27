---
sidebar_position: 9
title: USB-MIDI & TRS UART MIDI
---

# USB-MIDI 1.0 Host & TRS UART MIDI (`p4_usb_midi.h` & `p4_uart_midi.h`)

**Headers**: [`p4_usb_midi.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_usb_midi.h) • [`p4_uart_midi.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_uart_midi.h)  
**Sources**: [`p4_usb_midi.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_usb_midi.c) • [`p4_uart_midi.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_uart_midi.c)

`p4_usb_midi` turns the Waveshare ESP32-P4-WIFI6-DEV-KIT USB-A port into a **class-compliant USB-MIDI 1.0 Host** (verified with **Akai MPK Mini Mk4**). To work reliably behind the onboard CH334 USB hub without a Split Transaction Translator (TT), `p4_usb_midi_start()` forces DWC2 Full/Low-Speed mode (`usb_dwc_ll_hcfg_set_fsls_supp_only()`), holds VBUS off for 80 ms on warm resets, clears Bulk IN/OUT endpoint halts/toggles on attach, and automatically recovers stalled transfers.

---

## 1. USB-MIDI 1.0 Host (`p4_usb_midi.h`)

### `p4_usb_midi_start()`
```c
esp_err_t p4_usb_midi_start(const p4_usb_midi_config_t *config);
```

| Field in `config` | Type & Default | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `forward_to_audio` | `bool` (`true`) | Automatically posts decoded `p4_event_t` messages (with 7-bit velocity/CC normalized to `val / 127.0f` and 14-bit pitch bend mapped to `(val14 - 8192) / 8192.0f`) into Core 1's lock-free `p4_audio_post_event()` queue. |
| `event_cb` | `p4_usb_midi_event_cb_t` | Optional Core 0 hook `(const p4_event_t *evt, const uint8_t raw_packet[4], void *ctx)` for routing MIDI CCs to `p4_controls_handle_midi_cc()`, logging, or feeding raw 4-byte USB-MIDI packets into Layer 2 FM-1 firmwares. |
| `user_ctx` | `void *` | Opaque context pointer forwarded into `event_cb`. |

### `p4_usb_midi_get_status()`
```c
void p4_usb_midi_get_status(p4_usb_midi_status_t *out);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `out` | `p4_usb_midi_status_t *` | Receives `connected`, `has_out_ep`, `vid`, `pid`, ASCII `product_name`, `rx_packets`, and `tx_packets` for UI status badges and diagnostics. |

### USB-MIDI Output & SysEx Functions

| Function | Parameters & Protocol / Mathematical Need |
| :--- | :--- |
| `p4_usb_midi_send_packet(const uint8_t pkt[4])` | `pkt[4]`: Standard USB-MIDI 1.0 32-bit Event Packet (`[cable<<4 \| CIN, status, d1, d2]`). Protected by `s_out_mux` mutex and `s_out_done` completion semaphore (100 ms timeout) so multiple Core 0 tasks can transmit safely. |
| `p4_usb_midi_send_note_on(uint8_t ch, uint8_t note, uint8_t vel)` | `ch` (`0..15`), `note` (`0..127`), `vel` (`0..127`). Encodes CIN `0x09`, status `0x90 \| (ch & 0x0F)`, masking data bytes with `0x7F` to preserve MIDI framing bit 7 = 0. |
| `p4_usb_midi_send_note_off(uint8_t ch, uint8_t note, uint8_t vel)` | `ch` (`0..15`), `note` (`0..127`), `vel` (`0..127`). Encodes CIN `0x08`, status `0x80 \| (ch & 0x0F)`. |
| `p4_usb_midi_send_cc(uint8_t ch, uint8_t cc, uint8_t value)` | `ch` (`0..15`), `cc` (`0..127`), `value` (`0..127`). Encodes CIN `0x0B` for controller LED/parameter feedback. |
| `p4_usb_midi_send_realtime(uint8_t status_byte)` | `status_byte`: `0xF8` (24 PPQN MIDI Clock), `0xFA` (Start), `0xFB` (Continue), `0xFC` (Stop). Encodes CIN `0x0F`. |
| `p4_usb_midi_send_sysex(const uint8_t *data, size_t len)` | `data` (starting with `0xF0`, ending with `0xF7`), `len` (`>= 1`). Automatically segments arbitrary payloads into 3-byte continuation packets (CIN `0x04`) and final 1/2/3-byte end packets (CIN `0x05`/`0x06`/`0x07`) per USB-MIDI 1.0 spec Table 4-1. |

---

## 2. Hardware TRS / DIN UART MIDI (`p4_uart_midi.h`)

### `p4_uart_midi_start()`
```c
esp_err_t p4_uart_midi_start(const p4_uart_midi_config_t *cfg);
```

| Field in `cfg` | Type & Range | Hardware / Logical Need |
| :--- | :--- | :--- |
| `uart_num` | `int` (`UART_NUM_1` or `UART_NUM_2`) | Selects the ESP32-P4 UART peripheral configured at exact MIDI standard **31,250 baud**, 8N1, no flow control (avoid `UART_NUM_0` which is the USB console). |
| `tx_gpio` / `rx_gpio` | `int` (`-1` to disable direction) | Physical GPIOs connected to a 3.5 mm TRS Type-A or 5-pin DIN optocoupler circuit. Spawns `p4_uart_midi` RX task on Core 0 only when `rx_gpio >= 0`. |
| `forward_to_audio` | `bool` | Posts parsed running-status MIDI messages directly into Core 1 `p4_audio_post_event()`. |
| `cb` / `user_ctx` | `p4_uart_midi_cb_t`, `void *` | Optional Core 0 callback for every parsed UART MIDI event. |

### UART MIDI Transmit Helpers
- `p4_uart_midi_send_bytes(const uint8_t *data, size_t len)`: Transmits raw bytes over the configured UART TX pin.
- `p4_uart_midi_send_note_on(ch, note, vel)` / `send_note_off(ch, note, vel)` / `send_cc(ch, cc, val)` / `send_clock()`: Zero-allocation 1-to-3-byte MIDI 1.0 transmitters.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_usb_midi_start()` & `event_cb` | Core 0 USB Host task | Runs in the USB Host client context (`4 KB` stack). Blocking operations (`fopen`, heavy drawing, or `vTaskDelay`) inside `event_cb` stall Bulk IN polling and drop incoming MIDI notes! | Keep `event_cb` fast (`< 100 µs`): forward CCs via `p4_controls_handle_midi_cc()` or `p4_surface_process_midi()` and let `forward_to_audio = true` post notes lock-free to Core 1. |
| `p4_usb_midi_send_*()` / `send_sysex()` | **Core 0 only** (blocks on `s_out_mux` + 100 ms USB OUT semaphore) | **Never call from Core 1 `render_cb`!** Rapid SysEx OLED/RGB updates (e.g. every frame) can block Core 0 UI for up to `100 ms` if a controller disconnects mid-transfer. | Gate pad LED / OLED updates to only send when state actually changes, and skip TX if `p4_usb_midi_get_status()` reports `!connected \|\| !has_out_ep`. |
| `p4_uart_midi_start()` & `p4_uart_midi_send_*()` | Core 0 (`UART_NUM_1/2`) | At `31,250` baud (`~3.1 KB/s`), sending `> 30` 3-byte messages in one burst fills the UART TX FIFO and blocks. Never use `UART_NUM_0` (USB console). | Keep `p4_uart_midi_send_*()` on Core 0 and avoid spamming dense CC sweeps over DIN MIDI (`<= 50 Hz` per CC). |
