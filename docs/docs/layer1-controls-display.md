---
sidebar_position: 3
title: Controls, Display & USB-MIDI
---

# Controls, Display & USB-MIDI

## Unified Physical Hardware + Web UI Control Surface (`p4_controls.h`)

Layer 1 provides a single control registry that binds **optional physical hardware** (GPIO buttons, rotary encoders, ADC potentiometers/faders, pressure-sensitive pads) and **automatically generated Web UI widgets** to the exact same `ctrl_id`.

When a synth developer registers controls with `p4_ctrl_register()`, Layer 1 serializes the schema to JSON over SDIO → C6 → WebSocket so the browser UI dynamically renders the exact control layout — whether or not physical knobs are soldered to the board yet.

### Explicit Web UI Widget Styles (`p4_widget_style_t`)

Developers choose the exact visual widget for every control via `.widget`:

| Enum | JSON `w` | Browser Rendering | Best For |
| :--- | :--- | :--- | :--- |
| `P4_WIDGET_AUTO` | *(inferred)* | Infers from `.type` (`pot`→knob, `fader`→slider, `button`→button/switch) | Quick prototyping |
| `P4_WIDGET_SLIDER` | `"slider"` | Horizontal/vertical range fader | Volume, mixer levels, ADSR faders |
| `P4_WIDGET_KNOB` | `"knob"` | 270° SVG rotary knob (vertical drag, scroll wheel, double-click reset) | Cutoff, resonance, FM index, pan |
| `P4_WIDGET_SWITCH` | `"switch"` | Illuminated latching ON/OFF toggle pill | Bypass, mode toggles, arpeggiator latch |
| `P4_WIDGET_BUTTON` | `"button"` | Tactile momentary button with firmware-driven LED indicator | Transport (`PLAY`, `REC`), page keys (`FX`, `ENV`, `LFO`) |
| `P4_WIDGET_ENCODER` | `"encoder"` | Endless notched rotary encoder (`-1` / `+1` delta buttons + drag/wheel) | Menu navigation, presets, algorithms |
| `P4_WIDGET_PAD` | `"pad"` | Velocity/pressure-sensitive MPC-style pad | Drum triggers, chord pads |
| `P4_WIDGET_LED` | `"led"` | Read-only status LED indicator | Clip, sync, step indicators |

### Firmware-Driven LED Feedback (`p4_ctrl_set_led`)

Physical buttons like `PLAY`, `REC`, `ARP`, `SEQ`, or active page indicators can be illuminated dynamically by your synth firmware:

```c
// brightness: 0 = OFF, 1..127 = soft glow (.glow), 128..255 = bright lit (.lit)
p4_ctrl_set_led(CTRL_ID_PLAY, is_playing ? 255 : 0);
```

Whenever any LED changes, `p4_controls_leds_dirty()` triggers `p4_sdio_link` (at 30 Hz) to broadcast a compact JSON frame `{"type":"leds","m":[[id,brightness],...]}` to all connected Web UI clients.

### Binding Physical Hardware Later

Every `p4_ctrl_desc_t` includes optional physical hardware fields (`.gpio_a`, `.gpio_b`, `.adc_channel`, `.has_hw_binding`). When you wire physical potentiometers, encoders, or buttons to the ESP32-P4 headers, Layer 1 polls them and fires the exact same `p4_ctrl_cb_t` callback while syncing the live value back to the Web UI (tagged with a `•HW` badge).

---

## Pluggable Display HAL (`p4_display.h`)

`p4_display` manages a **240×240 RGB565 framebuffer allocated in 32 MB PSRAM** (`115.2 KB`) and dispatches dirty rectangles to any number of registered `p4_display_sink_t` outputs simultaneously:

```c
typedef struct {
    const char *name;
    uint16_t width;
    uint16_t height;
    void *ctx;
    void (*flush_rect)(void *ctx, int x, int y, int w, int h, const uint16_t *fb);
} p4_display_sink_t;
```

- **Virtual Display Sink (Built-in)**: Registered automatically by `p4_sdio_link_start()`. Marks dirty 8-row bands for 30 Hz PackBits RLE streaming to the browser `<canvas>`.
- **Adding a Physical MIPI-DSI or SPI LCD Later**: Implement a `flush_rect` callback that DMA-blits `(x, y, w, h)` to your physical display controller and call `p4_display_register_sink(&my_lcd_sink)`. Both the physical screen and the browser Virtual Display will stay mirrored in real time!

---

## Class-Compliant USB-MIDI 1.0 Host (`p4_usb_midi.h`)

- Supports **any class-compliant USB-MIDI 1.0 controller** (tested live with the **Akai MPK Mini Mk4**).
- Runs on Core 0 at priority 8; automatically parses 4-byte USB-MIDI event packets (`Note On`, `Note Off`, `CC`, `Pitch Bend`, `Program Change`) and posts them to both:
  1. The Core 1 lock-free audio event queue (`p4_audio_post_event()`), and
  2. An optional raw 4-byte packet callback (`p4_usb_midi_start(cb, ctx)`) used by Layer 2 FM-1 firmwares.
- `p4_usb_midi_get_status(&status)` reports connection state, product string (e.g. `"MPK mini IV"`), and RX packet counter to the Web UI MIDI badge.
