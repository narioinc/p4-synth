---
title: Mixer, USB Audio, Link, Panel HW & Tools
sidebar_position: 10
---

# Mixer, USB Audio, Link, Enclosure Panel HW, UI Widgets, Patch I/O & Profiler

Studio connectivity, mastering, P4-1 enclosure hardware integration, native 7" touch widgets, portable project I/O, and real-time DSP profiling.

---

## 1. 8-Channel Stereo Mixer & Master Limiter (`p4_mixer.h`)

- **Per-Channel Strip (`p4_mix_ch_params_t`)**: `gain` (`[0..2]`), equal-power `pan` (`[-1..+1]`), 3-band biquad EQ (`eq_low_db` 120 Hz shelf, `eq_mid_db` 1 kHz peaking Q=0.9, `eq_high_db` 6 kHz shelf, each `±12 dB`), `2` post-fader stereo Aux sends, `mute`/`solo`, and `sidechain_duck` (`[0..1]`).
- **Sidechain Ducker (`p4_mixer_set_sidechain_source`)**: Uses a fast 2 ms attack / 140 ms release peak detector on the trigger channel (e.g., Kick) to pump/duck target tracks.
- **Master Bus**: Instantaneous-attack / 80 ms-release brickwall peak limiter (`limiter_thresh` default `0.95`) followed by `p4_fast_tanhf()` soft ceiling, with smoothed RMS/peak meters and `p4_mixer_get_limiter_gr_db()`.

---

## 2. USB Audio Class (UAC) Streaming Bridge (`p4_usb_audio.h`)

Lock-free stereo S24-in-`int32_t` ring buffers with `P4_UAC_FMT_S16_LE` (UAC 1.0, 4 bytes/frame) and `P4_UAC_FMT_S24_3LE` (UAC 2.0, 6 bytes/frame) wire packing:
- **`p4_usb_audio_push_tx(left, right, frames)`**: IRAM-safe, lock-free enqueue from Core 1 audio callback.
- **`p4_usb_audio_pull_tx_bytes(dst, max_bytes)`**: Packs wire-format PCM into USB Isochronous IN packets (zero-pads on underrun).
- **`p4_usb_audio_push_rx_bytes` / `p4_usb_audio_pop_rx`**: Optional host DAW → synth return path.

---

## 3. Wireless Ableton Link-Style Tempo & Phase Sync (`p4_ableton_link.h`)

Synchronizes `bpm`, continuous `beat` timeline, `quantum` (bar length, e.g. `4.0`), and transport state over UDP beacons (`P4_LINK_DEFAULT_PORT = 20808`) via the ESP32-C6 Wi-Fi bridge.
- **`p4_link_handle_beacon()`**: Computes wrapped bar-phase error `e in [-Q/2, +Q/2]` against remote peers.
- **`p4_link_tick(link, now_us)`**: Applies a smooth ~250 ms phase-locked loop (PLL) correction so sequencers lock to the bar downbeat without audio glitches.

---

## 4. Unified P4-1 Enclosure Hardware Driver (`p4_panel_hw.h`)

Unifies the physical P4-1 enclosure controls into a single `p4_panel_event_t` callback stream:
- **10 × EC11 Rotary Encoders** (`p4_panel_hw_inject_encoder`): Dynamic velocity acceleration (`1×` slow, `2×` medium `< 45 ms`, `4×` fast `< 18 ms`) + push-switch events.
- **2 × 92 mm Slide Faders** (`p4_panel_hw_inject_fader` / `p4_panel_hw_set_fader_target`): 1-pole ADC smoothing, `0.4%` jitter deadband, and soft-takeover **pickup/catch mode** when switching synth pages.
- **5 × v2 HTTM Capacitive Touch Buttons** (`PLAY`, `PAUSE`, `REC`, `MUTE`, `SHIFT`): 18 ms hardware debounce in `p4_panel_hw_poll(now_us)` with automatic `evt.shifted` tagging whenever `SHIFT` is held.

---

## 5. Native 7" RGB565 Touch Synth UI Widgets (`p4_ui_widgets.h`)

Zero-allocation widgets drawn directly to `p4_display.h` (work natively on both the 1280×720 7" DSI Touch LCD and the WebUI Virtual Display):
- **X/Y Kaoss / Morph Pad**: `p4_ui_draw_xypad()` + `p4_ui_touch_xypad()`
- **Trigger-Locked Oscilloscope**: `p4_ui_draw_scope()` (automatic rising-edge zero-crossing trigger search)
- **FFT Spectrum Analyzer**: `p4_ui_draw_spectrum()` (bars + peak caps)
- **Interactive ADSR Editor**: `p4_ui_draw_adsr()` + `p4_ui_touch_adsr()` (draggable A, D/S, R breakpoints)
- **Isomorphic Touch Pad Grid**: `p4_ui_draw_pad_grid()` + `p4_ui_touch_pad_grid()`

---

## 6. Portable JSON Patch & Project I/O (`p4_patch_io.h`)

Zero-dependency JSON serializer/parser for `.p4patch` / `.p4proj` documents (`name`, `synth_id`, `version`, `bpm`, `swing`, and up to `64` named float parameters):
- `p4_patch_to_json()` / `p4_patch_from_json()` for WebUI/network transfer.
- `p4_patch_save_file()` / `p4_patch_load_file()` for direct SD card persistence.

---

## 7. Real-Time DSP Profiler (`p4_profiler.h`)

- `p4_profiler_register_slot(p, name)` + IRAM-safe `p4_profiler_begin()` / `p4_profiler_end()` time up to `16` Core 1 DSP stages in microseconds.
- `p4_profiler_commit_block()` computes smoothed `% CPU` against the DMA deadline (`(block_frames / fs) * 1e6 us`) and counts xruns.
- `p4_profiler_sample_memory()` (called on Core 0) refreshes SRAM/PSRAM free watermarks, and `p4_profiler_format_hud()` outputs a 1-line HUD string (`CPU 18.4% | XR 0 | SRAM 210K | PSRAM 28.4M`).

---

## Memory, Compute & Real-Time Optimization Caveats

| Module & Functions | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_mixer_*` (8-ch EQ + Aux + Limiter) | Core 1 (`~3 KB` SRAM) | Running 3-band biquad EQ on all 8 stereo channels = `48` biquads/sample (`~10–14%` Core 1). Updating EQ dB recalculates `sinf`/`cosf`/`powf` coefficients. | Only call channel EQ setters on knob change; mute/skip completely silent channels (`gain == 0` or `muted`) before mixing; bypass flat EQ bands (`|db| < 0.05f`). |
| `p4_usb_audio_push_tx()` / `pull_tx_bytes()` / `push_rx_bytes()` / `pop_rx()` | `push_tx` / `pop_rx` = Core 1; `pull_tx` / `push_rx` = Core 0 USB | `p4_usb_audio_push_tx()` is IRAM-safe, but oversizing the ring increases USB latency and SRAM usage (`16 KB` default). | Keep `P4_UAC_FMT_S16_LE` unless `24-bit` DAW capture is required (cuts USB bandwidth by 33%). |
| `p4_link_handle_beacon()` / `tick()` | **Core 0 only** | Network UDP parsing & PLL updates belong on Core 0. | Call `p4_link_tick()` at `100–250 Hz` on Core 0 and post beat/BPM updates to Core 1 via `p4_audio_post_event()`. |
| `p4_panel_hw_init/poll/inject_*` | **Core 0 only** | Polling I2C/ADC too fast (`> 250 Hz`) contends with GT9271 touch on `GPIO 7/8`. | Poll at `60–125 Hz` (or use MCP23017 `INT` pin on `GPIO 2/3`) and rely on built-in `0.4%` fader deadband to avoid flooding Core 1 events. |
| `p4_ui_draw_*` / `touch_*` | **Core 0 UI only** | Drawing full-screen `1280×720` scopes or pads at `60 Hz` writes `1.8 MB` PSRAM/frame, competing with PSRAM audio reads. | Cap UI redraws to **`25–30 Hz`** and use dirty-widget skipping (repaint static widgets like ADSR/EQ only when values change). |
| `p4_patch_to_json()` / `from_json()` / `save_file()` / `load_file()` | **Core 0 only** | File I/O and `snprintf`/`strtof` parsing block for `5–50 ms` — never call from Core 1. | Pass a `static` `2–4 KB` JSON buffer rather than allocating on a small task stack. |
| `p4_profiler_begin/end/commit_block` vs `sample_memory()` | `begin/end/commit` = Core 1; `sample_memory/format_hud` = **Core 0 only** | **`p4_profiler_sample_memory()` calls `heap_caps_get_free_size()` which acquires the heap spinlock — NEVER call it on Core 1!** | Sample memory at `1–2 Hz` on Core 0; keep profiler slots enabled in dev builds to catch CPU spikes early. |
