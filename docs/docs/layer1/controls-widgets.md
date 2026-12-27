---
sidebar_position: 5
title: Control Surface & Widgets (p4_controls.h)
---

# Unified Control Surface & Widgets (`p4_controls.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_controls.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_controls.h)  
**Source**: [`sdk/layer1/controls/p4_controls.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/controls/p4_controls.c)

`p4_controls.h` is the unified parameter & hardware control registry (up to `P4_MAX_CONTROLS = 96` controls). Registering a `p4_ctrl_desc_t` simultaneously:
1. Publishes a typed UI widget (`knob`, `slider`, `switch`, `button`, `encoder`, `pad`, `led`) to `http://p4-synth.local`.
2. Maps incoming MIDI CCs to normalized `0..1` control changes.
3. Optionally scans physical GPIO buttons, quadrature encoders, ESP32-P4 ADC pots/faders, and FSR pressure pads on Core 0 at 500 Hz.
4. Mirrors hardware/MIDI changes bidirectionally to the browser and mirrors firmware LED states to both physical LED GPIOs and Web UI buttons.

---

## Descriptor Fields (`p4_ctrl_desc_t`)

| Field | Type & Range | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `id` | `uint16_t` (`0..65535`) | Unique stable identifier forwarded in `P4_EVT_CTRL_VALUE` and WebSocket `0x04` packets. Never reused across different controls in the same synth. |
| `type` | `p4_ctrl_type_t` | Semantic hardware role (`FADER`, `POT`, `ENCODER`, `PAD`, `BUTTON`, `PIANO`, `LED`). Determines value clamping (`ENCODER` allows signed relative deltas; all others clamp to `[0.0, 1.0]`). |
| `widget` | `p4_widget_style_t` | Explicit Web UI rendering widget (`SLIDER`, `KNOB`, `SWITCH`, `BUTTON`, `ENCODER`, `PAD`, `LED`, or `P4_WIDGET_AUTO` to infer from `type` + `toggle`). |
| `group` / `label` / `unit` | `const char *` | Organizes controls into visual groups in the Web UI (`"Osc"`, `"Filter"`, `"FX"`) with human-readable labels and optional unit suffixes (`"Hz"`, `"ms"`, `"%"`). |
| `min` / `max` / `def` | `float` | Physical display range and initial normalized default (`def` in `0.0..1.0`). |
| `taper` | `p4_taper_t` | `LINEAR`, `LOG` (audio gain / frequency perception), or `EXP` (envelope decay curves). |
| `midi_cc` / `midi_note` | `int16_t` (`-1` or `0..127`) | Automatic MIDI CC binding for continuous controls, or MIDI Note binding for FSR/virtual drum pads. |
| `toggle` / `pressure_sensitive` | `bool` | `toggle=true` latches button state on rising edge (`0 -> 1 -> 0`); `pressure_sensitive=true` streams continuous FSR ADC aftertouch while held. |
| `hw` | `p4_hw_binding_t` | Optional physical pin/ADC/custom driver binding (see [Physical Hardware Controls](./controls-hardware)). |

---

## Function-Level API Reference

### `p4_controls_init()`
```c
esp_err_t p4_controls_init(const char *synth_name, const char *layout_mode);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `synth_name` | `const char *` (max 47 chars) | Displayed in the Web UI header and serialized in the JSON schema `"synth"` field so the browser knows which firmware is active. |
| `layout_mode` | `const char *` (max 23 chars) | Hint for Web UI layout renderer (e.g. `"layer1_dynamic"`, `"layer1_nova"`, `"layer2_fm1"`). |

---

### `p4_ctrl_register()`
```c
esp_err_t p4_ctrl_register(const p4_ctrl_desc_t *desc);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `desc` | `const p4_ctrl_desc_t *` (non-NULL) | Copied into the internal slot table, initializes `slot->value = desc->def`, and configures any bound physical GPIOs or ESP32-P4 ADC1 channels (`ADC_ATTEN_DB_12` for full 0–3.1 V swing). |

- **Returns**: `ESP_OK` or `ESP_ERR_NO_MEM` if `P4_MAX_CONTROLS` (96) is exceeded.

---

### `p4_controls_set_callback()`
```c
void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `cb` | `p4_ctrl_change_cb_t` | Global Core 0 listener `(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)` invoked whenever any control changes from hardware, Web UI, USB-MIDI, or internal code. |
| `user_ctx` | `void *` | Opaque context pointer passed back to `cb`. |

---

### `p4_ctrl_set_value()` & `p4_ctrl_get_value()`
```c
void  p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src);
float p4_ctrl_get_value(uint16_t id);
```

| Parameter | Type & Range | Logical / Mathematical Need |
| :--- | :--- | :--- |
| `id` | `uint16_t` | Registered control ID. |
| `value` | `float` (`0..1`, or signed delta for `ENCODER`) | Clamped to `[0.0, 1.0]` for non-encoder types, posted lock-free to Core 1 via `p4_audio_post_event(P4_EVT_CTRL_VALUE)`, dispatched to `s_cb`, and mirrored to the Web UI via `p4_sdio_link_send_ctrl()` when `src` is `HARDWARE` or `USB_MIDI` (preventing feedback loops when `src == WEBUI`). |
| `src` | `p4_ctrl_source_t` | Origin (`INTERNAL`, `HARDWARE`, `WEBUI`, `USB_MIDI`) used for loop prevention in bidirectional sync. |

---

### `p4_ctrl_set_led()`
```c
void p4_ctrl_set_led(uint16_t id, uint8_t level);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `id` | `uint16_t` | Target control ID (e.g., `PLAY`, `REC`, `ARP`, `HOLD`). |
| `level` | `uint8_t` (`0..255`) | LED brightness (`0` = off, `1..255` = dim glow to full bright). Marks `s_leds_dirty = true` for 30 Hz Web UI sync and immediately drives `hw.led_gpio` if bound. |

---

### `p4_controls_handle_midi_cc()`
```c
void p4_controls_handle_midi_cc(uint8_t cc, float norm_val);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `cc` | `uint8_t` (`0..127`) | Incoming MIDI CC number matched against every registered control's `midi_cc`. |
| `norm_val` | `float` (`0.0..1.0`) | Normalized CC value (`raw_cc / 127.0f`) routed via `p4_ctrl_set_value(..., P4_CTRL_SRC_USB_MIDI)`. |

---

### `p4_controls_start_hw_scanner()`, `p4_controls_serialize_schema()` & `p4_controls_serialize_leds()`
- `p4_controls_start_hw_scanner()`: Spawns `p4_hw_io` on Core 0 at **500 Hz (2 ms tick)** scanning 3-sample debounced GPIO buttons, 4-bit Gray-code quadrature encoders, IIR-smoothed ADC pots (`alpha = 0.25`, `0.008` hysteresis deadband to suppress ADC LSB jitter), FSR pads, and custom hooks.
- `p4_controls_serialize_schema(char *out_buf, size_t out_size)`: Writes compact JSON schema (`{"synth":...,"controls":[...]}`) into `out_buf` (returns bytes written).
- `p4_controls_serialize_leds(char *out_buf, size_t out_size)`: Writes compact LED state JSON (`{"type":"leds","m":[[id,lvl],...]}`) and clears the dirty flag.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_controls_init()` / `p4_ctrl_register()` | Core 0 startup only | Static registry holds `P4_MAX_CONTROLS = 96` controls (`~12 KB` SRAM). Registering `> 60` controls produces a large JSON schema (`> 4 KB`) that must fit in `p4_sdio_link`'s buffer. | Keep labels/groups concise (`<= 12` chars) and register only actively used controls (`<= 48` recommended for fast Web UI schema sync). |
| `p4_ctrl_set_value()` / `get_value()` | Core 0 (never call `set_value` from Core 1!) | `p4_ctrl_set_value()` triggers `s_cb`, posts to Core 1, and sends SDIO packets to C6 (`p4_sdio_link_send_ctrl`). Calling it inside a tight loop or from Core 1 floods SDIO and causes audio xruns! | Always pass the true `src` (`P4_CTRL_SRC_WEBUI` vs `HARDWARE` vs `USB_MIDI`) to prevent WebUI echo loops; skip calling when `fabsf(new_val - old_val) < 0.002f`. |
| `p4_ctrl_set_led()` | Core 0 (or Core 1? **Core 0 only** if `led_gpio` is bound) | Marks dirty flag for `30 Hz` WebUI batch sync; avoid calling every audio block on Core 1. | Update step-sequencer LEDs at `30 Hz` from the Core 0 UI tick rather than per-step on Core 1. |
| `p4_controls_handle_midi_cc()` | Core 0 MIDI callback | Linearly scans registered controls (`O(N)`). Safe at MIDI CC rates (`<= 1 kHz`). | Coalesce rapid CC floods on Core 0 if multiple controllers send continuous aftertouch/expression simultaneously. |
| `p4_controls_start_hw_scanner()` | Core 0 (`500 Hz`, `2 ms` tick) | Spawns `p4_hw_io` task; heavy blocking `P4_HW_CUSTOM` I2C reads inside the `2 ms` scanner will starve Core 0 Wi-Fi/touch tasks! | Keep `custom_read` hooks fast (`< 200 µs`) or rate-divide I2C reads inside your hook (e.g. every `4th` tick = `125 Hz`). |
| `p4_controls_serialize_schema()` / `serialize_leds()` | Core 0 SDIO only | Uses `snprintf()` into caller's buffer; never allocate a `4 KB` output buffer on a small task stack. | Reuse a `static` `4 KB` scratch buffer in `p4_sdio_link`. |
