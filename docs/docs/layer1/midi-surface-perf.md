---
sidebar_position: 10
title: MIDI Performance & Controller Profiles
---

# MIDI Performance Engine & Controller Surface Profiles

**Headers**: [`p4_midi_perf.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_midi_perf.h) • [`p4_midi_surface.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_midi_surface.h)  
**Sources**: [`p4_midi_perf.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_midi_perf.c) • [`p4_midi_surface.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/midi/p4_midi_surface.c)

These two optional Layer 1 modules solve both sides of advanced MIDI controller integration (such as the **Akai MPK Mini Mk4**) without breaking Layer 2 FM-1 ports:
1. **`p4_midi_perf.h`** — Universal host-side **Scale Quantizer**, **1-Finger Chord Engine**, **Arpeggiator + Latch**, **24-PPQN USB-MIDI Clock Master Out**, and **4-Lane 64-Step Parameter Automation Recorder**.
2. **`p4_midi_surface.h`** — **Pluggable `VID:PID` Controller Profile Registry** (ships with **Akai MPK Mini Mk4 `0x09E8:0x005D`** + Generic fallback), **Universal MIDI Learn** persisted to `/sdcard/midi_maps/<VID>_<PID>.json`, and RGB pad / OLED feedback hooks.

---

## 1. Musical Performance & Automation (`p4_midi_perf.h`)

### Clock & Quantization Math
- **24-PPQN MIDI Clock Period**: `tick_us = 2,500,000 / bpm` (`60,000,000 / (bpm * 24)`). Sending `0xF8` every tick locks external controller Arps & Note Repeat (e.g., Akai MPK Mini Mk4) tightly to the synth's tempo.
- **16th-Note Step Divider**: Every 6 PPQN ticks advances `step_index` (`0..63` = 4 bars) for both the Arpeggiator and 4-lane CC Automation playback.
- **12-Bit Pitch-Class Scale Masks**: Each scale (`Major = 0x0AB5`, `Minor = 0x05AD`, `Dorian = 0x06AD`, `Phrygian = 0x05AB`, `Pent Major = 0x0295`, `Pent Minor = 0x04A9`, `Blues = 0x04E9`) snaps out-of-scale notes to the nearest valid scale degree.

### Function-Level API Reference

| Function | Parameters & Logical / Musical Need |
| :--- | :--- |
| `p4_perf_init(p, bpm, note_cb, ctx)` | Initializes state at `bpm` (`40..240`). If `note_cb == NULL`, quantized/chord/arp notes post directly to Core 1 `p4_audio_post_event()`. |
| `p4_perf_set_scale(p, scale, root_note)` | `scale` (`P4_SCALE_CHROMATIC..P4_SCALE_BLUES`), `root_note` (`0=C .. 11=B`). |
| `p4_perf_set_chord(p, chord)` | `chord` (`OFF`, `POWER5`, `MAJOR`, `MINOR`, `MAJ7`, `MIN7`, `SUS2`, `SUS4`) expands every incoming note into up to 4 cleanly tracked notes. |
| `p4_perf_set_arp(p, mode, latch, octaves)` | `mode` (`OFF`, `UP`, `DOWN`, `UPDOWN`, `RANDOM`), `latch` (holds chord after keys lift until next chord is pressed), `octaves` (`1..3`). |
| `p4_perf_set_bpm(p, bpm, send_usb_clock)` | Updates tempo and optionally enables 24-PPQN `0xF8` MIDI Clock transmission over `p4_usb_midi_send_realtime()`. |
| `p4_perf_handle_note(p, note_on, ch, note, vel)` | Entry point for incoming Note On/Off events; applies scale quantization, chord expansion, and arp/latch sorting. |
| `p4_perf_record_ctrl(p, ctrl_id, value)` | Records knob/CC values into up to 4 automation lanes (`64` 16th-note steps each) when `p->auto_rec == true`. |
| `p4_perf_tick(p, now_us)` | Driven periodically on Core 0 (`esp_timer_get_time()`); emits MIDI Clock, steps the Arpeggiator, and replays recorded CC automation via `p4_ctrl_set_value()`. |

---

## 2. Pluggable Controller Profiles & MIDI Learn (`p4_midi_surface.h`)

### Built-In Profiles
- **Akai MPK Mini Mk4 (`0x09E8:0x005D`)**: Translates Knobs `CC 70–77` → `P4_SURF_EVT_KNOB(0..7)`, Channel 10 Pads `Notes 36–51` (Banks A/B) → `P4_SURF_EVT_PAD_DOWN/UP(0..15)`, Transport/Perf `CC 115–119` → `STOP/PLAY/REC/QUANTIZE/LOOP`, and supports RGB pad LED SysEx (`0xF0 0x47 0x00 0x5D 0x65 ... 0xF7`).
- **Generic USB-MIDI (`0x0000:0x0000`)**: Wildcard fallback for any class-compliant controller.

### Function-Level API Reference

| Function | Parameters & Logical Need |
| :--- | :--- |
| `p4_surface_init(cb, user_ctx)` | Registers built-in profiles and binds the semantic `p4_surface_cb_t` listener. |
| `p4_surface_register_profile(profile)` | Adds a custom `VID:PID` `p4_midi_profile_t` (e.g., Arturia MiniLab, Novation Launchkey, Korg nanoKONTROL) without modifying synth code. |
| `p4_surface_process_midi(ev)` | Routes incoming MIDI through: (1) active MIDI Learn capture, (2) saved user MIDI Learn bindings, and (3) the matched `VID:PID` controller profile. |
| `p4_surface_learn_start(target_ctrl_id)` | Arms MIDI Learn so the next incoming CC binds permanently to `target_ctrl_id`. |
| `p4_surface_save_map()` / `p4_surface_load_map()` | Persists/restores user MIDI Learn bindings per controller at `/sdcard/midi_maps/<VID>_<PID>.json`. |
| `p4_surface_set_pad_rgb(pad_idx, r, g, b)` | Sends vendor-specific RGB LED feedback over USB-MIDI Bulk OUT when supported by the active profile. |
| `p4_surface_set_oled_text(line1, line2)` | Sends 2-line display text to controllers with built-in OLED screens when supported by the active profile. |
