---
sidebar_position: 10
title: MIDI Performance & Controller Profiles
---

# MIDI Performance Engine & Controller Surface Profiles

**Headers**: [`p4_midi_perf.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_midi_perf.h) • [`p4_midi_surface.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_midi_surface.h)  
**Sources**: [`p4_midi_perf.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_midi_perf.c) • [`p4_midi_surface.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_midi_surface.c)

These two optional Layer 1 modules provide **universal host-side musical intelligence** (Scale Quantizer, 1-Finger Chords, Arpeggiator + Latch, 24-PPQN MIDI Clock Out, and 4-Lane Parameter Automation) alongside **pluggable `VID:PID` hardware controller profiles** (shipping with **Akai MPK Mini Mk4**, **Arturia MiniLab 3**, **Novation Launchkey Mk3/Mk4**, **KORG nanoKONTROL2**, and **Universal MIDI Learn** saved to microSD).

---

## 1. Musical Performance & Automation (`p4_midi_perf.h`)

### Timing & Pitch-Class Mathematics
```text
24-PPQN Clock Period:  tick_us = 60,000,000 / (bpm * 24) = 2,500,000 / bpm
16th-Note Step:        every 6 PPQN ticks -> 64 steps = 4 full bars
Scale Quantization:    pc = ((midi_note - root_note) % 12 + 12) % 12
                       valid if (k_scale_masks[scale] & (1 << pc)) != 0
```

### Function-Level API Reference (`p4_midi_perf.h`)

#### `p4_perf_init()`
```c
void p4_perf_init(p4_midi_perf_t *p, float bpm, p4_perf_note_out_cb_t note_cb, void *ctx);
```
| Parameter | Type & Range | Musical / Logical Need |
| :--- | :--- | :--- |
| `p` | `p4_midi_perf_t *` (non-NULL) | Engine state struct holding scale, chord, sorted held-note array, clock phase, and 4 automation lanes. |
| `bpm` | `float` (`40.0 .. 240.0`) | Initial master tempo clamped to safe musical bounds so `2500000.0f / bpm` never overflows or stalls. |
| `note_cb` | `p4_perf_note_out_cb_t` (optional) | Custom note output sink `(bool on, uint8_t ch, uint8_t note, float vel, void *ctx)`. Pass `NULL` to automatically post into Core 1 `p4_audio_post_event()`. |
| `ctx` | `void *` | Opaque context pointer forwarded into `note_cb`. |

#### `p4_perf_quantize_note()` & `p4_perf_set_scale()`
```c
uint8_t p4_perf_quantize_note(const p4_midi_perf_t *p, uint8_t midi_note);
void    p4_perf_set_scale(p4_midi_perf_t *p, p4_scale_type_t scale, uint8_t root_note);
```
| Parameter | Type & Range | Musical / Mathematical Need |
| :--- | :--- | :--- |
| `midi_note` | `uint8_t` (`0..127`) | Raw incoming MIDI note snapped to the nearest valid scale degree (preferring downward snap on tie) using the 12-bit pitch-class bitmask. |
| `scale` | `p4_scale_type_t` (`0..7`) | Selects `CHROMATIC`, `MAJOR`, `MINOR`, `DORIAN`, `PHRYGIAN`, `PENT_MAJOR`, `PENT_MINOR`, or `BLUES`. |
| `root_note` | `uint8_t` (`0..11`, `0=C .. 11=B`) | Transposes the 12-bit scale mask to any musical key (`root_note % 12`). |

#### `p4_perf_set_chord()` & `p4_perf_set_arp()`
```c
void p4_perf_set_chord(p4_midi_perf_t *p, p4_chord_type_t chord);
void p4_perf_set_arp(p4_midi_perf_t *p, p4_arp_mode_t mode, bool latch, uint8_t octaves);
```
| Parameter | Type & Range | Musical / Logical Need |
| :--- | :--- | :--- |
| `chord` | `p4_chord_type_t` (`0..7`) | Expands each quantized note by fixed semitone intervals (`POWER5=[0,7]`, `MAJOR=[0,4,7]`, `MINOR=[0,3,7]`, `MAJ7=[0,4,7,11]`, `MIN7=[0,3,7,10]`, `SUS2=[0,2,7]`, `SUS4=[0,5,7]`). |
| `mode` | `p4_arp_mode_t` | `OFF`, `UP`, `DOWN`, `UPDOWN`, or `RANDOM`. Switching to `OFF` immediately sends Note-Off for `last_arp_note` to prevent stuck drones. |
| `latch` | `bool` | When `true`, releasing keys keeps the chord arpeggiating until a new chord is pressed (`physical_down == 0` triggers clean replacement on the next Note-On). |
| `octaves` | `uint8_t` (`1..3`) | Number of upward octave transpositions (`+0`, `+12`, `+24` semitones) cycled across `held_count * octaves` total arp steps. |

#### `p4_perf_set_bpm()`, `p4_perf_handle_note()`, `p4_perf_record_ctrl()` & `p4_perf_tick()`
```c
void p4_perf_set_bpm(p4_midi_perf_t *p, float bpm, bool send_usb_clock);
void p4_perf_handle_note(p4_midi_perf_t *p, bool note_on, uint8_t ch, uint8_t note, float vel);
void p4_perf_record_ctrl(p4_midi_perf_t *p, uint16_t ctrl_id, float value);
void p4_perf_tick(p4_midi_perf_t *p, uint64_t now_us);
```
| Parameter | Type & Range | Real-Time / Logical Need |
| :--- | :--- | :--- |
| `send_usb_clock` | `bool` | Enables 24-PPQN `0xF8` transmission via `p4_usb_midi_send_realtime(0xF8)` so hardware controllers (like Akai MPK Mini Mk4) lock their internal Arp & Note Repeat to P4's BPM. |
| `note_on`, `ch`, `note`, `vel` | `bool`, `uint8_t`, `uint8_t`, `float` | Routes incoming keyboard notes through Scale Quantize → Chord expansion → sorted Arp buffer (or direct emission when Arp is off). |
| `ctrl_id`, `value` | `uint16_t`, `float` (`0..1`) | Stamps parameter movements into up to 4 automation lanes (`64` 16th-note steps each) when `p->auto_rec == true`. |
| `now_us` | `uint64_t` (`esp_timer_get_time()`) | Monotonic microsecond clock driving phase-accurate 24-PPQN ticks (with drift catch-up clamp `> 4 * tick_us`). Call every 2–5 ms on Core 0. |

---

## 2. Pluggable Controller Profiles & MIDI Learn (`p4_midi_surface.h`)

### Function-Level API Reference (`p4_midi_surface.h`)

#### `p4_surface_init()` & `p4_surface_register_profile()`
```c
esp_err_t p4_surface_init(p4_surface_cb_t cb, void *user_ctx);
esp_err_t p4_surface_register_profile(const p4_midi_profile_t *profile);
```
| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `cb` / `user_ctx` | `p4_surface_cb_t`, `void *` | Semantic Core 0 callback receiving controller-agnostic `p4_surface_event_t` (`KNOB`, `PAD_DOWN`, `PAD_UP`, `TRANSPORT`, `BANK`). |
| `profile` | `const p4_midi_profile_t *` | Registers a `VID:PID` hardware descriptor (`translate`, `set_pad_rgb`, `set_oled_text`). Up to 16 profiles (`P4_SURFACE_MAX_PROFILES`); `0x0000:0x0000` acts as wildcard fallback. |

### Built-In Hardware Controller Profiles (`sdk/layer1/midi/profiles/`)

All built-in profiles are auto-registered by `p4_surface_init()` and matched automatically via USB `VID:PID` upon enumeration:

| Profile File | Controller | `VID:PID` | Knobs / Faders (`P4_SURF_EVT_KNOB`) | Pads / Buttons (`PAD_DOWN`/`UP`) | Hardware Feedback |
| :--- | :--- | :--- | :--- | :--- | :--- |
| `akai_mpk_mini_mk4.c` | **Akai MPK Mini Mk4** | `0x09E8:0x005D` | Knobs 0–7 (`CC 70–77`) | Pads 0–15 (Ch 10, `Notes 36–51`) | RGB Pad SysEx (`0x47`) |
| `arturia_minilab3.c` | **Arturia MiniLab 3** | `0x1C75:0x020A` | Encoders 0–7 (`CC 74,71,76,77,93,18,19,16`), Faders 8–11 (`CC 82,83,85,17`) | Pads 0–15 (Ch 10, `Notes 36–51`) | RGB Pad SysEx + **2-Line OLED SysEx** (`00 20 6B`) |
| `novation_launchkey.c` | **Novation Launchkey Mini Mk3 / Mini Mk4 / 25 Mk3** | `0x1235:0x0102`, `0x0142`, `0x0134` | Pots 0–7 (`CC 21–28`) | Pads 0–15 (Ch 10 `Notes 36–51` or Session Ch 1 `96–103` / `112–119`) | RGB Pad SysEx (`00 20 29`) |
| `korg_nanokontrol.c` | **KORG nanoKONTROL2** | `0x0944:0x0117` | Knobs 0–7 (`CC 16–23`), Faders 8–15 (`CC 0–7`) | Solo 0–7 (`CC 32–39`), Mute 8–15 (`CC 48–55`) | Button LED CC Echo (`127`/`0`) |
| `p4_midi_surface.c` | **Generic USB-MIDI** | `0x0000:0x0000` | Any `CC 1–127` (`id & 0x0F`) | — (use MIDI Learn) | — |

#### `p4_surface_process_midi()`
```c
bool p4_surface_process_midi(const p4_event_t *ev);
```
| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `ev` | `const p4_event_t *` | Priority routing pipeline: (1) captures CC if MIDI Learn is armed, (2) checks saved per-controller MIDI Learn table, (3) translates via active `VID:PID` profile. Returns `true` if consumed so caller skips raw fallback. |

#### MIDI Learn & Persistence (`p4_surface_learn_*`, `p4_surface_save_map`, `p4_surface_load_map`)
```c
void      p4_surface_learn_start(uint16_t target_ctrl_id);
void      p4_surface_learn_cancel(void);
bool      p4_surface_is_learning(uint16_t *out_target_ctrl_id);
esp_err_t p4_surface_save_map(void);
esp_err_t p4_surface_load_map(void);
void      p4_surface_clear_map(void);
```
| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `target_ctrl_id` | `uint16_t` | Layer 1 `p4_controls` ID bound to the very next incoming MIDI CC from any controller. Persisted per hardware unit to `/sdcard/midi_maps/<VID>_<PID>.json`. |

#### Hardware Feedback (`p4_surface_set_pad_rgb`, `p4_surface_set_oled_text`)
```c
esp_err_t p4_surface_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b);
esp_err_t p4_surface_set_oled_text(const char *line1, const char *line2);
```
| Parameter | Type & Range | Protocol / Logical Need |
| :--- | :--- | :--- |
| `pad_idx` | `uint8_t` (`0..15`) | Target hardware pad index. On Akai MPK Mini Mk4, encodes 7-bit RGB (`r>>1, g>>1, b>>1`) into Manufacturer `0x47` SysEx sent over USB-MIDI Bulk OUT. |
| `r`, `g`, `b` | `uint8_t` (`0..255`) | Full 8-bit RGB color automatically scaled to 7-bit MIDI data safety (`0..127`) by the profile driver. |
| `line1`, `line2` | `const char *` | Two-line status text for controllers with built-in OLED screens (`ESP_ERR_NOT_SUPPORTED` if the connected controller has no OLED). |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_perf_tick()` | **Core 0 only** (`2–5 ms` cadence) | When `send_usb_clock == true`, emits `24-PPQN` USB-MIDI `0xF8` packets (`48 Hz` @ 120 BPM) which take `s_out_mux` on Core 0. Never call from Core 1! | Call from a dedicated lightweight Core 0 timer/loop (`vTaskDelay(pdMS_TO_TICKS(2))`), not inside the slower `30 Hz` UI render loop (`33 ms` jitter blurs arpeggiator timing). |
| `p4_perf_init()` / `handle_note()` / `record_ctrl()` | Core 0 (`~1.2 KB` SRAM) | Allocating `p4_midi_perf_t` on a small stack wastes stack headroom. | Declare `static p4_midi_perf_t` and always pass `NULL` for `note_cb` to use the lock-free Core 1 queue directly. |
| `p4_surface_save_map()` / `load_map()` | **Core 0 only** (microSD FATFS) | Blocks for `5–30 ms` while writing `/sdcard/midi_maps/<VID>_<PID>.json`. | Call `load_map()` once on USB attach and `save_map()` only when exiting MIDI Learn mode. |
| `p4_surface_set_pad_rgb()` / `set_oled_text()` | **Core 0 only** (USB-MIDI SysEx TX) | Sends multi-packet USB Bulk OUT SysEx (`2–5 ms` per pad). Updating all 16 pads every UI frame (`480` SysEx/sec) will saturate Full-Speed USB! | Cache the last sent RGB/text per pad and only call `set_pad_rgb()` / `set_oled_text()` on state transitions. |
