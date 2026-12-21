---
sidebar_position: 5
title: Unified Controls & Web UI Widgets (p4_controls.h)
---

# Unified Control Surface & Web UI Widgets (`p4_controls.h`)

`p4_controls` is the unified registry that binds **optional physical hardware**, **USB-MIDI CCs**, and **automatically generated Web UI widgets** to the same `ctrl_id` (up to `P4_MAX_CONTROLS = 96`).

When your firmware calls `p4_ctrl_register()`, Layer 1 automatically serializes a compact JSON schema over SDIO → ESP32-C6 → WebSocket so `http://p4-synth.local` renders the exact interactive control surface with zero HTML/JS edits.

---

## Enums & Structs

### `p4_ctrl_type_t`
| Enum | Meaning |
| :--- | :--- |
| `P4_CTRL_FADER` | Linear or logarithmic fader slider |
| `P4_CTRL_POT` | Continuous rotary potentiometer (`0.0..1.0`) |
| `P4_CTRL_ENCODER` | Endless rotary encoder (sends signed detent deltas `-1` / `+1`) |
| `P4_CTRL_PAD` | Velocity & pressure-sensitive MPC-style pad |
| `P4_CTRL_BUTTON` | Momentary or toggle tactile button with optional LED |
| `P4_CTRL_PIANO` | Piano keybed descriptor |
| `P4_CTRL_LED` | Standalone read-only LED indicator |

### `p4_widget_style_t` (Explicit Web UI Rendering)
Developers explicitly choose how each control renders in the browser via `.widget`:

| Enum | JSON `w` | Visual Widget in Web UI | Interaction |
| :--- | :--- | :--- | :--- |
| `P4_WIDGET_AUTO` | *(omitted)* | Inferred from `.type` & `.toggle` | Default |
| `P4_WIDGET_SLIDER` | `"slider"` | Linear range fader | Drag / touch |
| `P4_WIDGET_KNOB` | `"knob"` | 270° SVG arc rotary knob | Vertical drag, mouse wheel, double-click reset |
| `P4_WIDGET_SWITCH` | `"switch"` | Latching ON/OFF illuminated pill | Click toggles `0.0` / `1.0` |
| `P4_WIDGET_BUTTON` | `"button"` | Tactile button with firmware LED dot | Press sends `1.0`, release sends `0.0` |
| `P4_WIDGET_ENCODER` | `"encoder"` | Endless notched wheel + `-` / `+` step buttons | Sends `-1.0` / `+1.0` relative deltas |
| `P4_WIDGET_PAD` | `"pad"` | Velocity-sensitive pad | Triggers note or control |
| `P4_WIDGET_LED` | `"led"` | Read-only status LED | Driven by `p4_ctrl_set_led()` |

### `p4_ctrl_source_t`
```c
typedef enum {
    P4_CTRL_SRC_INTERNAL = 0,
    P4_CTRL_SRC_HARDWARE,
    P4_CTRL_SRC_WEBUI,
    P4_CTRL_SRC_USB_MIDI,
} p4_ctrl_source_t;
```

### `p4_ctrl_desc_t`
```c
typedef struct {
    uint16_t id;              /* Unique control ID (e.g. 100..399) */
    p4_ctrl_type_t type;
    p4_widget_style_t widget; /* Explicit Web UI widget style */
    const char *group;        /* UI section header (e.g. "Transport", "Synth", "FX") */
    const char *label;        /* Short label shown on widget */
    const char *unit;         /* Optional unit suffix ("Hz", "ms", "%") */
    float min, max, def;      /* Range and initial default value */
    p4_taper_t taper;         /* P4_TAPER_LINEAR, LOG, or EXP */
    int16_t midi_cc;          /* Bound MIDI CC (0..127), or -1 if unbound */
    int16_t midi_note;        /* Bound MIDI Note for pads/buttons, or -1 */
    bool pressure_sensitive;  /* True for FSR/piezo aftertouch pads */
    bool toggle;              /* True for latching switch, false for momentary */
    uint16_t panel_x, panel_y, panel_w, panel_h; /* Optional explicit layout */
    p4_hw_binding_t hw;       /* Optional physical GPIO/ADC/Encoder binding */
} p4_ctrl_desc_t;
```

---

## Function Reference

### `p4_controls_init()`
```c
esp_err_t p4_controls_init(const char *synth_name, const char *layout_mode);
```
Clears the control registry and sets the display title (`synth_name`) and layout mode (`"layer1_nova"`, `"layer1_dynamic"`, or `"layer2_fm1"`) sent in the Web UI schema header.

### `p4_ctrl_register()`
```c
esp_err_t p4_ctrl_register(const p4_ctrl_desc_t *desc);
```
Registers a control descriptor into the registry and initializes its value to `desc->def`. Returns `ESP_ERR_NO_MEM` if `P4_MAX_CONTROLS` (96) is reached.

### `p4_controls_set_callback()`
```c
typedef void (*p4_ctrl_change_cb_t)(uint16_t id, float value, p4_ctrl_source_t src, void *user_ctx);
void p4_controls_set_callback(p4_ctrl_change_cb_t cb, void *user_ctx);
```
Registers the global listener invoked whenever any control changes from Web UI, USB-MIDI CC, physical hardware, or internal code.

### `p4_controls_start_hw_scanner()`
```c
esp_err_t p4_controls_start_hw_scanner(void);
```
Starts the Core 0 background task that scans any controls with `hw.type != P4_HW_NONE` (debounced GPIO buttons, quadrature encoders, ADC pots/faders, FSR pads).

### `p4_ctrl_set_value()` / `p4_ctrl_get_value()`
```c
void  p4_ctrl_set_value(uint16_t id, float value, p4_ctrl_source_t src);
float p4_ctrl_get_value(uint16_t id);
```
Updates or reads a control's normalized value. `p4_ctrl_set_value()` invokes the registered `p4_ctrl_change_cb_t` AND posts a `P4_EVT_CTRL_VALUE` event to Core 1's audio queue.

### `p4_ctrl_set_led()`
```c
void p4_ctrl_set_led(uint16_t id, uint8_t level);
```
Sets a control's LED brightness (`0` = OFF, `1..127` = soft `.glow`, `128..255` = bright `.lit`). Automatically drives any bound `hw.led_gpio` AND marks the Web UI LED state dirty for 30 Hz broadcast.

### `p4_controls_handle_midi_cc()`
```c
void p4_controls_handle_midi_cc(uint8_t cc, float norm_val);
```
Routes an incoming USB-MIDI CC (`0..127`, normalized `0.0..1.0`) to every registered control whose `.midi_cc == cc`, calling `p4_ctrl_set_value(..., P4_CTRL_SRC_USB_MIDI)`.

### Schema & LED Serialization (Used by `p4_sdio_link`)
```c
size_t p4_controls_serialize_schema(char *out_buf, size_t out_size);
size_t p4_controls_get_leds(uint8_t *out_buf, size_t max_len);
bool   p4_controls_leds_dirty(void);
size_t p4_controls_serialize_leds(char *out_buf, size_t out_size);
```
- `p4_controls_serialize_schema()` emits compact JSON (`{"type":"schema","name":...,"controls":[...]}`).
- `p4_controls_serialize_leds()` emits `{"type":"leds","m":[[id,level],...]}` and clears the dirty flag.
