---
title: Mixer, USB Audio, Link, Panel HW & Tools
sidebar_position: 10
---

# Mixer, USB Audio Device, Ableton Link, Enclosure Panel HW, UI Widgets, Patch I/O & Profiler

Seven studio connectivity, mixing, hardware-enclosure, UI, persistence, and profiling modules in **Layer 1 (`sdk/layer1`)**:

| Header | Core | Responsibility |
| :--- | :-: | :--- |
| [`p4_mixer.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_mixer.h) | Core 1 | 8-channel stereo mixer with 3-band EQ, 2 aux sends, sidechain ducking, brickwall master limiter, RMS/peak meters |
| [`p4_usb_audio.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_usb_audio.h) | Core 1 / Core 0 | Lock-free UAC 1.0/2.0 USB **Device** stereo PCM streaming bridge (synth ↔ DAW) |
| [`p4_ableton_link.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_ableton_link.h) | Core 0 | Wireless Ableton Link-style UDP tempo, beat & bar-phase PLL sync via ESP32-C6 |
| [`p4_panel_hw.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_panel_hw.h) | Core 0 | Unified P4-1 enclosure driver: 10× EC11 encoders (w/ accel), 2× 92 mm faders (w/ pickup/catch), 5× HTTM touch buttons |
| [`p4_ui_widgets.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_ui_widgets.h) | Core 0 | Zero-allocation RGB565 touch widgets: X/Y Pad, Trigger-Locked Scope, FFT Spectrum, ADSR Editor, Pad Grid |
| [`p4_patch_io.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_patch_io.h) | Core 0 | Zero-dependency `.p4patch` / `.p4proj` JSON serializer & microSD file loader/saver |
| [`p4_profiler.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_profiler.h) | Core 1 / Core 0 | Microsecond Core 1 DSP stage profiler (16 slots), xrun tracker, heap watermark HUD |

---

## 1. 8-Channel Stereo Mixer & Master Limiter (`p4_mixer.h`)

### Constants & Structs
```c
#define P4_MIXER_MAX_CHANNELS 8
#define P4_MIXER_NUM_AUX      2

typedef struct {
    float gain;                        /* Channel fader gain [0.0 .. 2.0] (1.0 = 0 dB) */
    float pan;                         /* Equal-power pan [-1.0 = L .. 0.0 = C .. +1.0 = R] */
    float eq_low_db;                   /* 120 Hz low-shelf gain in dB [-12.0 .. +12.0] */
    float eq_mid_db;                   /* 1000 Hz peaking (Q=0.9) gain in dB [-12.0 .. +12.0] */
    float eq_high_db;                  /* 6000 Hz high-shelf gain in dB [-12.0 .. +12.0] */
    float aux_send[P4_MIXER_NUM_AUX];  /* Post-fader stereo aux sends [0.0 .. 1.0] */
    float sidechain_duck;              /* Ducking depth from sidechain_src_ch [0.0 .. 1.0] */
    bool  mute;
    bool  solo;
} p4_mix_ch_params_t;
```
`p4_mixer_t` also exposes `master_gain` (`[0.0 .. 2.0]`), `limiter_thresh` (`[0.2 .. 1.0]`, default `0.95`), `master_rms_l/r`, `master_peak_l/r`, and per-channel `ch[i].rms_l/r` & `ch[i].peak`.

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_mixer_init(p4_mixer_t *m, float sample_rate, uint8_t num_channels)` | Core 0 | Initializes `num_channels` (`1..8`) with unity gain, center pan, flat 3-band EQ, `master_gain = 1.0f`, `limiter_thresh = 0.95f`, `sidechain_src_ch = -1`. |
| `void p4_mixer_set_channel(p4_mixer_t *m, uint8_t ch_idx, const p4_mix_ch_params_t *params)` | Core 0/1 | Copies `params` into `ch[ch_idx]` and recomputes its 3-band biquad EQ coefficients. Call only when a knob/EQ changes. |
| `void p4_mixer_set_sidechain_source(p4_mixer_t *m, int8_t src_ch)` | Core 0/1 | Selects channel `src_ch` (`0..num_channels-1`, e.g., Kick) to drive the 2 ms attack / 140 ms release sidechain envelope (`-1` disables ducking). |
| `void p4_mixer_process(p4_mixer_t *m, const float * const *in_l, const float * const *in_r, float * const *aux_l, float * const *aux_r, float *out_l, float *out_r, uint32_t frames)` | Core 1 | Mixes all `num_channels` tracks (`in_l[c] == NULL` skips channel; `in_r[c] == NULL` treats `in_l[c]` as mono), applies 3-band EQ, sidechain ducking, pan, mute/solo, writes post-fader aux sends into optional `aux_l[0..1]`/`aux_r[0..1]`, and applies master brickwall limiter + `p4_fast_tanhf()` soft ceiling into `out_l`/`out_r` (overwritten). |
| `float p4_mixer_get_limiter_gr_db(const p4_mixer_t *m)` | Core 0 | Returns current master limiter gain reduction in dB (`0.0f` = idle, negative = active limiting). |

---

## 2. USB Audio Class (UAC) Device Streaming Bridge (`p4_usb_audio.h`)

Lock-free stereo PCM ring buffers for streaming **ESP32-P4 → Host DAW** (and optional DAW → Synth return) when running in USB Device mode. *(For **USB Host** capture from external guitar/audio interfaces, see [`p4_usb_audio_host.h`](./usb-audio-guitar).)*

```c
typedef enum {
    P4_UAC_FMT_S16_LE = 0, /* 16-bit signed LE stereo (4 bytes/frame, UAC 1.0) */
    P4_UAC_FMT_S24_3LE,    /* 24-bit packed LE stereo (6 bytes/frame, UAC 2.0) */
} p4_uac_format_t;

typedef struct {
    uint32_t        sample_rate; /* Nominal sample rate (default 48000 Hz) */
    p4_uac_format_t format;      /* P4_UAC_FMT_S16_LE or P4_UAC_FMT_S24_3LE */
    uint32_t        ring_frames; /* Power-of-2 capacity in stereo frames (default 2048) */
    bool            enable_rx;   /* Also allocate host->synth return ring */
} p4_uac_config_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `esp_err_t p4_usb_audio_init(const p4_uac_config_t *cfg)` | Core 0 | Allocates TX (and optional RX) stereo rings (`NULL` uses `P4_UAC_CONFIG_DEFAULT()`). |
| `void p4_usb_audio_deinit(void)` | Core 0 | Frees TX/RX ring buffers. |
| `uint32_t p4_usb_audio_push_tx(const float *left, const float *right, uint32_t frames)` | Core 1 | Lock-free IRAM-safe enqueue of rendered float32 `[-1..+1]` audio into TX ring. Returns frames enqueued. |
| `size_t p4_usb_audio_pull_tx_bytes(uint8_t *dst_bytes, size_t max_bytes)` | Core 0 USB | Packs wire-format PCM (`S16_LE` or `S24_3LE`) into USB ISO IN packet `dst_bytes` (zero-pads on underrun). Returns bytes written. |
| `size_t p4_usb_audio_push_rx_bytes(const uint8_t *src_bytes, size_t len_bytes)` | Core 0 USB | Unpacks incoming USB ISO OUT host audio into RX ring. Returns bytes consumed. |
| `uint32_t p4_usb_audio_pop_rx(float *left, float *right, uint32_t frames)` | Core 1 | Pops host→synth stereo float32 audio (zero-fills on underrun). Returns frames popped. |
| `void p4_usb_audio_set_streaming(bool active)` / `void p4_usb_audio_get_stats(p4_uac_stats_t *out)` | Core 0 | Sets UAC alternate-setting active state / reads `tx_frames_pushed`, `tx_frames_sent`, `tx_overruns`, `rx_frames_received`, `rx_underruns`, `host_streaming`. |

---

## 3. Wireless Ableton Link-Style Tempo & Phase Sync (`p4_ableton_link.h`)

Synchronizes `bpm`, continuous `beat` timeline, `quantum` (beats per bar, e.g., `4.0`), and `playing` state over UDP port **`20808`** (`P4_LINK_DEFAULT_PORT`, magic `0x50344C4B` `"P4LK"`).

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_link_init(p4_ableton_link_t *link, float bpm, float quantum)` | Core 0 | Initializes session with random `peer_id`, initial `bpm` (`20..300`), and `quantum` (`4.0f` for 4/4). |
| `void p4_link_set_enabled(p4_ableton_link_t *link, bool enabled)` | Core 0 | Enables or disables network peer synchronization. |
| `void p4_link_set_bpm(p4_ableton_link_t *link, float bpm)` / `p4_link_set_playing(link, playing)` | Core 0 | Updates local tempo / transport state (broadcast on next outgoing beacon). |
| `void p4_link_tick(p4_ableton_link_t *link, uint64_t now_us)` | Core 0 | Advances `link->beat` to `now_us` (`esp_timer_get_time()`), applying a smooth ~250 ms PLL pull toward `phase_error_beats` so local sequencers lock to the bar downbeat without audio glitches. |
| `double p4_link_get_phase(const p4_ableton_link_t *link)` | Core 0 | Returns `fmod(beat, quantum) ∈ [0.0, quantum)`. |
| `size_t p4_link_build_beacon(p4_ableton_link_t *link, uint64_t now_us, uint8_t *out_buf, size_t max_len)` | Core 0 | Serializes a packed `p4_link_beacon_t` packet for UDP broadcast. Returns bytes written (`sizeof(p4_link_beacon_t)` or `0` if `max_len` too small). |
| `esp_err_t p4_link_handle_beacon(p4_ableton_link_t *link, const uint8_t *data, size_t len, uint64_t now_us)` | Core 0 | Validates `P4_LINK_MAGIC`, ignores own `peer_id`, adopts peer BPM/quantum, and computes wrapped bar-phase error `e ∈ [-Q/2, +Q/2]` for `p4_link_tick()`. |

---

## 4. Unified P4-1 Enclosure Panel Driver (`p4_panel_hw.h`)

Combines **10× EC11 rotary encoders**, **2× 92 mm slide faders**, and **5× v2 HTTM capacitive touch buttons** (`PLAY`, `PAUSE`, `REC`, `MUTE`, `SHIFT`) into one debounced, velocity-accelerated event callback.

```c
typedef enum { P4_HTTM_PLAY = 0, P4_HTTM_PAUSE, P4_HTTM_REC, P4_HTTM_MUTE, P4_HTTM_SHIFT } p4_httm_btn_t;
typedef enum {
    P4_PANEL_EVT_ENC_TURN = 0, /* value = accelerated signed detent delta (±1, ±2, ±4) */
    P4_PANEL_EVT_ENC_PUSH,     /* value = 1.0 (pressed) or 0.0 (released) */
    P4_PANEL_EVT_FADER_MOVE,   /* value = smoothed, deadbanded [0.0 .. 1.0] */
    P4_PANEL_EVT_HTTM_PRESS,   /* value = 1.0 */
    P4_PANEL_EVT_HTTM_RELEASE, /* value = 0.0 */
} p4_panel_evt_type_t;

typedef struct {
    p4_panel_evt_type_t type;
    uint8_t             index;   /* Encoder [0..9], Fader [0..1], or p4_httm_btn_t [0..4] */
    bool                shifted; /* true when P4_HTTM_SHIFT is held */
    float               value;
} p4_panel_event_t;
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `esp_err_t p4_panel_hw_init(const p4_panel_hw_config_t *cfg, p4_panel_evt_cb_t cb, void *user_ctx)` | Configures HTTM GPIOs, pickup/catch mode (`fader_pickup_mode`), encoder acceleration (`encoder_accel`), and event callback `cb`. Pass `P4_PANEL_HW_CONFIG_DEFAULT()` as a starting point. |
| `void p4_panel_hw_poll(uint64_t now_us)` | Polls HTTM GPIOs with 18 ms debounce from a 60–200 Hz Core 0 task, emitting `P4_PANEL_EVT_HTTM_PRESS/RELEASE` with `shifted` auto-populated. |
| `void p4_panel_hw_inject_encoder(uint8_t enc_idx, int8_t raw_delta, uint64_t now_us)` | Feeds a raw `+1`/`-1` detent for encoder `0..9`; applies velocity acceleration (`1×` slow, `2×` `< 45 ms`, `4×` `< 18 ms`) when enabled. |
| `void p4_panel_hw_inject_enc_push(uint8_t enc_idx, bool pressed)` | Emits `P4_PANEL_EVT_ENC_PUSH` for encoder switch `0..9`. |
| `void p4_panel_hw_inject_fader(uint8_t fader_idx, float raw_norm)` | Feeds normalized `[0..1]` reading for fader `0..1`; applies 1-pole smoothing, `0.4%` jitter deadband, and soft-takeover pickup/catch gating. |
| `void p4_panel_hw_set_fader_target(uint8_t fader_idx, float target_norm)` | Arms pickup/catch mode after switching synth pages so the physical fader must cross `target_norm` before taking over. |
| `bool p4_panel_hw_is_shifted(void)` | Returns `true` while the HTTM `SHIFT` touch button is held. |

---

## 5. Native 7" RGB565 Touch Synth UI Widgets (`p4_ui_widgets.h`)

All widgets are zero-allocation and draw directly onto the active `p4_display.h` RGB565 framebuffer using `p4_ui_rect_t { int x, y, w, h; }`:

| Widget | Draw Function | Touch Handler | Key Parameters |
| :--- | :--- | :--- | :--- |
| **X/Y Kaoss / Morph Pad** | `void p4_ui_draw_xypad(const p4_ui_xypad_t *pad)` | `bool p4_ui_touch_xypad(p4_ui_xypad_t *pad, int tx, int ty)` | `rect`, `x_val/y_val ∈ [0..1]`, optional `label_x`/`label_y`, `accent_col` (RGB565). Touch returns `true` if inside `rect`. |
| **Trigger-Locked Scope** | `void p4_ui_draw_scope(p4_ui_rect_t rect, const float *samples, uint32_t count, uint16_t trace_col)` | — | Searches `samples[0..count-1]` (recommend `>= 128`) for a rising-edge zero-crossing so periodic waveforms lock rock-steady. |
| **FFT Spectrum Bars** | `void p4_ui_draw_spectrum(p4_ui_rect_t rect, const float *bins, uint16_t num_bins, uint16_t bar_col, uint16_t peak_col)` | — | Renders `num_bins` normalized `[0..1]` magnitude bars with peak caps in `peak_col`. |
| **Interactive ADSR** | `void p4_ui_draw_adsr(const p4_ui_adsr_t *adsr)` | `bool p4_ui_touch_adsr(p4_ui_adsr_t *adsr, int tx, int ty, bool pressed)` | `a, d, s, r ∈ [0..1]`, `active_node` (`-1`, `0=A`, `1=D/S`, `2=R`), `line_col`. Touch updates nodes and returns `true` on change. |
| **Isomorphic Pad Grid** | `void p4_ui_draw_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols, int active_idx, uint16_t root_col, uint16_t pad_col)` | `int p4_ui_touch_pad_grid(p4_ui_rect_t rect, uint8_t rows, uint8_t cols, int tx, int ty)` | Draws `rows × cols` grid highlighting `active_idx` (`-1` = none). Hit-test returns `[0 .. rows*cols-1]` or `-1`. |

---

## 6. Portable JSON Patch & Project I/O (`p4_patch_io.h`)

Zero-dependency JSON serializer/parser for `.p4patch` and `.p4proj` files (up to `P4_PATCH_MAX_PARAMS = 64` named float key-value pairs + `name`, `synth_id`, `version`, `bpm`, `swing`).

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_patch_doc_init(p4_patch_doc_t *doc, const char *name, const char *synth_id)` | Core 0 | Initializes empty doc with `version = 1`, `bpm = 120.0f`, `swing = 0.0f`, copying `name` (max 31 chars) and `synth_id` (max 23 chars). |
| `esp_err_t p4_patch_doc_set(p4_patch_doc_t *doc, const char *key, float value)` | Core 0 | Updates existing `key` (max 23 chars) or appends a new entry. Returns `ESP_ERR_NO_MEM` if all 64 slots are full. |
| `float p4_patch_doc_get(const p4_patch_doc_t *doc, const char *key, float default_val)` | Core 0 | Looks up `key`; returns `default_val` if absent. |
| `size_t p4_patch_to_json(const p4_patch_doc_t *doc, char *out_buf, size_t max_len)` | Core 0 | Serializes `doc` to compact UTF-8 JSON into `out_buf`. Returns bytes written (`0` if `max_len` overflows). |
| `esp_err_t p4_patch_from_json(const char *json, size_t len, p4_patch_doc_t *out_doc)` | Core 0 | Parses UTF-8 JSON buffer of length `len` back into `out_doc`. |
| `esp_err_t p4_patch_save_file(const p4_patch_doc_t *doc, const char *path)` / `p4_patch_load_file(path, out_doc)` | Core 0 | Writes/reads JSON directly to/from a microSD VFS path (e.g., `"/sdcard/projects/lead.p4patch"`). |

---

## 7. Real-Time DSP Profiler (`p4_profiler.h`)

Times up to **`P4_PROF_MAX_SLOTS = 16`** Core 1 DSP stages in microseconds against the real-time DMA block deadline (`budget_us = block_frames / sample_rate * 1e6`).

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_profiler_init(p4_profiler_t *p, uint32_t sample_rate, uint16_t block_frames)` | Core 0 | Zeroes profiler and sets `budget_us = (block_frames * 1e6f) / sample_rate` (e.g., `1333.3 µs` for 64 frames @ 48 kHz). |
| `int p4_profiler_register_slot(p4_profiler_t *p, const char *name)` | Core 0 | Registers a named stage (e.g., `"OSC"`, `"FX"`, `"MIX"`). Returns slot ID `[0..15]` or `-1` if full. |
| `void p4_profiler_begin(p4_profiler_t *p, int slot_id)` / `p4_profiler_end(p, slot_id)` | Core 1 | Bracket any DSP section inside `render_cb` using `esp_timer_get_time()` to update `last_us`, exponentially smoothed `avg_us`, and `peak_us`. |
| `void p4_profiler_commit_block(p4_profiler_t *p, uint32_t total_block_us)` | Core 1 | Updates smoothed `total_cpu_pct = 100.0f * total_block_us / budget_us` and increments `xruns` if `total_block_us > budget_us`. |
| `void p4_profiler_sample_memory(p4_profiler_t *p)` | **Core 0 ONLY** | Calls `heap_caps_get_free_size()` to update `free_sram_kb`, `min_sram_kb`, and `free_psram_kb`. **Never call on Core 1!** |
| `void p4_profiler_reset_peaks(p4_profiler_t *p)` | Core 0 | Clears `peak_us` on all slots and resets `xruns = 0`. |
| `void p4_profiler_format_hud(const p4_profiler_t *p, char *out_buf, size_t max_len)` | Core 0 | Formats `"CPU 18.4% | XR 0 | SRAM 210K | PSRAM 28.4M"` into `out_buf`. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Module & Functions | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_mixer_*` | Core 1 (`~3 KB` SRAM) | 3-band EQ on 8 stereo channels = `48` biquads/sample (`~10–14%` Core 1). `p4_mixer_set_channel()` recalculates trig coefficients. | Call `set_channel()` only on knob change; pass `NULL` in `in_l[c]` for silent tracks. |
| `p4_usb_audio_*` | `push_tx/pop_rx` Core 1; `pull_tx/push_rx` Core 0 | Default 2048-frame ring uses `16 KB` SRAM. | Use `P4_UAC_FMT_S16_LE` unless 24-bit DAW capture is required (saves 33% USB bandwidth). |
| `p4_link_*` | **Core 0 only** | Network UDP & `double` PLL math belong on Core 0. | Tick at `100–250 Hz` on Core 0 and forward BPM/beat sync to Core 1 via `p4_audio_post_event()`. |
| `p4_panel_hw_*` | **Core 0 only** | Polling I2C/ADC `> 250 Hz` contends with GT9271 touch on `GPIO 7/8`. | Poll at `60–125 Hz` (or use MCP23017 `INT` on `GPIO 2/3`). |
| `p4_ui_draw_*` | **Core 0 UI only** | Drawing full `1280×720` frames at 60 Hz writes `1.8 MB/frame` to PSRAM. | Cap UI redraws to **`15–30 Hz`** and skip unchanged static widgets. |
| `p4_patch_*` | **Core 0 only** | File I/O and JSON parsing block for `5–50 ms`. | Use a `static` `2–4 KB` JSON buffer instead of task stack. |
| `p4_profiler_sample_memory()` | **Core 0 ONLY** | Acquires ESP-IDF heap spinlocks — calling on Core 1 causes audio xruns. | Sample at `1–2 Hz` on Core 0 while keeping `begin/end/commit_block` on Core 1. |
