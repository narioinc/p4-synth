---
title: Sample Slicing, Time-Stretch & Editing
sidebar_position: 11
---

# Sample Slicing, WSOLA Time-Stretch, Loop FX, Peak Cache & Resampling

Six modular **Layer 1 SDK** headers turning the ESP32-P4's **32 MB PSRAM** and **7" DSI touchscreen** into an MPC / Octatrack / SP-404-class sample workstation:

| Header | Core 0 / Core 1 | Responsibility |
| :--- | :--- | :--- |
| [`p4_sample_edit.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sample_edit.h) | Core 0 (offline) | Zero-crossing snap, DC removal, peak normalization, silence trim, reverse, fades, equal-power crossfade loop stitching, 4-point Hermite sample-rate conversion |
| [`p4_slicer.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_slicer.h) | Init/Slice Core 0 • Render Core 1 | Grid (`1..32`) & dual-window transient slicer + 8-voice polyphonic chop player with choke groups, reverse, per-slice pitch, pan, and 2 ms micro-fades |
| [`p4_timestretch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_timestretch.h) | Core 1 (`render_cb`) | WSOLA real-time independent tempo stretching (`0.5×..2.0×`) & pitch transposition (`-12..+12 st`) + automatic BPM warp |
| [`p4_wav_peaks.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wav_peaks.h) | Core 0 (UI) | 512-bin `int8_t` min/max peak cache (`< 2 ms` build) + 60 FPS RGB565 waveform renderer with zoom, slice lines, and playhead |
| [`p4_loop_fx.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_loop_fx.h) | Init Core 0 • Process Core 1 | BPM-synced Beat-Repeat stutter roll (`1/4..1/64`), Tape-Stop / Vinyl Brake, Ping-Pong playback, and inertia-smoothed touch scrubbing |
| [`p4_resample.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_resample.h) | Init Core 0 • Push Core 1 | Lock-free Core 1 internal bus resampler (immediate or threshold-armed) capturing directly into PSRAM for instant re-slicing |

---

## 1. Sample Editor & Crossfade Loop Builder (`p4_sample_edit.h`)

All functions in `p4_sample_edit.h` operate on **mono `float32`** PCM buffers (`[-1.0, +1.0]`) in PSRAM and must be called on **Core 0** while playback of that buffer is stopped or muted.

### `p4_sample_find_zero_crossing()`
```c
uint32_t p4_sample_find_zero_crossing(const float *pcm, uint32_t num_frames,
                                      uint32_t pos, uint32_t max_radius);
```
Searches outward from `pos` within `[pos - max_radius .. pos + max_radius]` for the nearest rising or falling zero-crossing (`pcm[i-1] * pcm[i] <= 0.0f`).
- **`pcm`** (`const float *`): Mono float32 audio buffer.
- **`num_frames`** (`uint32_t`): Total length of `pcm` in samples.
- **`pos`** (`uint32_t`): Desired edit or slice boundary index.
- **`max_radius`** (`uint32_t`): Maximum search distance in frames on each side of `pos` (e.g., `256` = `5.3 ms` @ `48 kHz`).
- **Returns** (`uint32_t`): Nearest zero-crossing frame index, or `pos` unchanged if no crossing exists within `max_radius`.

### `p4_sample_remove_dc()`
```c
void p4_sample_remove_dc(float *pcm, uint32_t num_frames);
```
Computes the global arithmetic mean across `[0 .. num_frames)` and subtracts it from every sample in place so asymmetrical recordings do not click at start/end boundaries or bias downstream compressors.
- **`pcm`** (`float *`): In-place mono float32 buffer.
- **`num_frames`** (`uint32_t`): Number of samples to process.

### `p4_sample_normalize_peak()`
```c
float p4_sample_normalize_peak(float *pcm, uint32_t num_frames, float target_peak);
```
Scans `pcm` for `max(|pcm[i]|)` and multiplies the entire buffer by `target_peak / max_abs`.
- **`pcm`** (`float *`): In-place mono float32 buffer.
- **`num_frames`** (`uint32_t`): Number of samples.
- **`target_peak`** (`float`): Desired peak linear amplitude (e.g., `0.95f` = `-0.45 dBFS`).
- **Returns** (`float`): Applied linear gain multiplier (`1.0f` if the buffer is silent / below epsilon).

### `p4_sample_find_trim_bounds()`
```c
void p4_sample_find_trim_bounds(const float *pcm, uint32_t num_frames, float threshold_lin,
                                uint32_t *out_start, uint32_t *out_end);
```
Scans from both ends of `pcm` to find the first and last frames whose magnitude exceeds `threshold_lin`.
- **`pcm`** (`const float *`): Source mono float32 buffer.
- **`num_frames`** (`uint32_t`): Total buffer length.
- **`threshold_lin`** (`float`): Linear silence threshold (e.g., `0.005f` ≈ `-46 dBFS`).
- **`out_start`** (`uint32_t *`): Receives the first active frame index (inclusive).
- **`out_end`** (`uint32_t *`): Receives the last active frame index (exclusive).

### `p4_sample_reverse()`, `p4_sample_fade_in()`, `p4_sample_fade_out()`
```c
void p4_sample_reverse(float *pcm, uint32_t num_frames);
void p4_sample_fade_in(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve);
void p4_sample_fade_out(float *pcm, uint32_t num_frames, uint32_t fade_frames, bool exp_curve);
```
- **`pcm`** (`float *`), **`num_frames`** (`uint32_t`): In-place mono float32 buffer and length.
- **`fade_frames`** (`uint32_t`): Number of frames at the start (`fade_in`) or end (`fade_out`) to ramp (clamped to `num_frames`). Typical click-guard value: `96..240` frames (`2..5 ms` @ `48 kHz`).
- **`exp_curve`** (`bool`): `false` = linear ramp (`t`); `true` = smooth quadratic/exponential curve (`t * t`) for natural acoustic fade-ins/outs.

### `p4_sample_crossfade_loop()`
```c
void p4_sample_crossfade_loop(float *pcm, uint32_t num_frames,
                              uint32_t loop_start, uint32_t loop_end,
                              uint32_t xfade_frames);
```
Stitches a seamless equal-power (`sin`/`cos`) loop seam across `[loop_end - xfade_frames .. loop_end)` by blending the pre-loop lead-in `[loop_start - xfade_frames .. loop_start)` into the loop tail.
- **`pcm`** (`float *`), **`num_frames`** (`uint32_t`): In-place sample buffer and total length.
- **`loop_start`** (`uint32_t`): Sustain loop start frame (must satisfy `loop_start >= xfade_frames`).
- **`loop_end`** (`uint32_t`): Sustain loop end frame (exclusive, `<= num_frames`).
- **`xfade_frames`** (`uint32_t`): Crossfade seam width in frames (e.g., `512..2048` frames = `10..42 ms`).

### `p4_sample_resample()`
```c
uint32_t p4_sample_resample(const float *src, uint32_t src_frames, uint32_t src_sr,
                            float *dst, uint32_t max_dst_frames, uint32_t dst_sr);
```
Converts a mono buffer from `src_sr` (e.g., `44100 Hz` or `22050 Hz`) to `dst_sr` (`48000 Hz`) using 4-point Catmull-Rom cubic Hermite interpolation.
- **`src`** (`const float *`), **`src_frames`** (`uint32_t`), **`src_sr`** (`uint32_t`): Input buffer, frame count, and original sample rate (Hz).
- **`dst`** (`float *`), **`max_dst_frames`** (`uint32_t`), **`dst_sr`** (`uint32_t`): Pre-allocated output buffer, capacity in frames, and target sample rate (Hz).
- **Returns** (`uint32_t`): Actual number of resampled frames written to `dst` (clamped to `max_dst_frames`).

---

## 2. Auto Transient & Grid Beat Slicer (`p4_slicer.h`)

### Constants & Data Structures
```c
#define P4_SLICER_MAX_SLICES 32
#define P4_SLICER_MAX_VOICES 8

typedef struct {
    uint32_t start;          /* Slice start frame in source PCM buffer */
    uint32_t end;            /* Slice end frame (exclusive) */
    float    pitch_semi;     /* Per-slice pitch shift in semitones [-24.0 .. +24.0] */
    float    gain;           /* Linear slice gain [0.0 .. 2.0] */
    float    pan;            /* Stereo pan [-1.0 = L .. 0.0 = C .. +1.0 = R] */
    uint8_t  choke_group;    /* 0 = polyphonic, 1..8 = chokes any active voice in same group */
    bool     reverse;        /* Play slice backwards from end -> start */
    bool     one_shot;       /* true = play full slice; false = gate-controlled release */
} p4_slice_t;

typedef struct {
    const float     *pcm;        /* External mono float32 sample buffer (PSRAM) */
    uint32_t         num_frames;
    float            sample_rate;
    uint8_t          num_slices;
    uint32_t         fade_frames; /* Micro-fade at slice edges (default 96 = 2 ms @ 48 kHz) */
    p4_slice_t       slices[P4_SLICER_MAX_SLICES];
    p4_slice_voice_t voices[P4_SLICER_MAX_VOICES];
    uint32_t         age_counter;
} p4_slicer_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_slicer_init(p4_slicer_t *s, const float *pcm, uint32_t num_frames, float sample_rate)` | Core 0 | Resets `s`, binds external PSRAM buffer `pcm` (`num_frames` @ `sample_rate` Hz), sets `fade_frames = 96` (`2 ms`). Does not allocate memory. |
| `uint8_t p4_slicer_slice_grid(p4_slicer_t *s, uint8_t num_slices, uint8_t choke_grp)` | Core 0 | Divides `[0 .. num_frames)` evenly into `num_slices` (`1..32`), snaps each boundary via `p4_sample_find_zero_crossing()`, assigns `choke_grp` (`0` = poly, `1..8` = MPC mono choke). Returns number of slices created. |
| `uint8_t p4_slicer_slice_transients(p4_slicer_t *s, float sensitivity, float min_gap_ms, uint8_t max_slices, uint8_t choke_grp)` | Core 0 | Runs dual-window RMS + high-frequency flux onset detection across `pcm`. `sensitivity` (`0.0` = loudest transients only .. `1.0` = sensitive); `min_gap_ms` (minimum slice spacing in ms, e.g., `60.0f`); `max_slices` (`1..32`); `choke_grp` (`0..8`). Snaps every hit to zero-crossing. Returns slice count. |
| `void p4_slicer_trigger(p4_slicer_t *s, uint8_t slice_idx, float velocity)` | Core 1 | Triggers `slices[slice_idx]` (`0..num_slices-1`) at linear `velocity` (`0.0..1.0`). Immediately ramps down any active voice sharing a non-zero `choke_group`, or steals the oldest voice if all `8` voices are busy. |
| `void p4_slicer_release(p4_slicer_t *s, uint8_t slice_idx)` | Core 1 | Begins a click-free micro-fade release on any active gated (`one_shot == false`) voice playing `slice_idx`. |
| `void p4_slicer_stop_all(p4_slicer_t *s)` | Core 1 | Immediately silences all 8 voices. |
| `void p4_slicer_render_add(p4_slicer_t *s, float *out_l, float *out_r, uint32_t frames)` | Core 1 | Renders all active voices with linear interpolation, per-slice pitch (`2^(pitch_semi/12)`), reverse playback, constant-power pan, and `fade_frames` edge ramps, **adding** into `out_l`/`out_r`. |

---

## 3. WSOLA Independent Time-Stretch & Pitch-Shift (`p4_timestretch.h`)

Implements **Waveform Similarity Overlap-Add (WSOLA)** using a `1024`-sample (`21.3 ms`) Hann window, `512`-sample (`50%`) constant-sum synthesis hop, and `±192`-sample (`±4 ms`) cross-correlation splice search so drum breaks and melodic loops stretch cleanly without pitch shifting.

### Constants & Struct
```c
#define P4_WSOLA_WIN_LEN     1024  /* ~21.3 ms Hann analysis/synthesis window @ 48 kHz */
#define P4_WSOLA_HOP_SYN     512   /* 50% overlap synthesis hop (constant-sum Hann) */
#define P4_WSOLA_SEARCH_RAD  192   /* +/- 4 ms cross-correlation search window */

typedef struct {
    const float *pcm;              /* Source mono float32 loop buffer in PSRAM */
    uint32_t     num_frames;
    float        sample_rate;
    float        stretch_ratio;    /* Playback speed [0.5 = half-speed .. 2.0 = double-speed] */
    float        pitch_semi;       /* Independent transposition [-12.0 .. +12.0] */
    bool         loop;             /* true = wrap seamlessly at sample end */
    bool         playing;
    /* ... internal analysis cursor & 1024-sample OLA work buffer (~4.2 KB) ... */
} p4_timestretch_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_timestretch_init(p4_timestretch_t *ts, const float *pcm, uint32_t num_frames, float sample_rate)` | Core 0 | Binds `ts` to external PSRAM mono buffer `pcm`, sets `stretch_ratio = 1.0f`, `pitch_semi = 0.0f`, `loop = true`. Zero heap allocation. |
| `void p4_timestretch_set(p4_timestretch_t *ts, float stretch_ratio, float pitch_semi)` | Core 0/1 | Sets independent tempo ratio (`0.5f..2.0f`) and pitch transposition (`-12.0f..+12.0f` semitones). |
| `void p4_timestretch_set_bpm_warp(p4_timestretch_t *ts, float src_bpm, float target_bpm)` | Core 0/1 | Computes `stretch_ratio = clamp(target_bpm / src_bpm, 0.5f, 2.0f)` so a loop recorded at `src_bpm` locks to `target_bpm` without changing pitch. |
| `void p4_timestretch_seek(p4_timestretch_t *ts, float norm_pos, bool start_playing)` | Core 0/1 | Moves the analysis playhead to `norm_pos ∈ [0.0f, 1.0f]` and sets `playing = start_playing`. |
| `float p4_timestretch_get_pos_norm(const p4_timestretch_t *ts)` | Core 0 | Returns live normalized playhead position `[0.0f .. 1.0f]` for UI cursor rendering. |
| `void p4_timestretch_process(p4_timestretch_t *ts, float *out, uint32_t frames)` | Core 1 | **Overwrites** `out[0..frames-1]` with time-stretched and pitch-shifted mono audio (zero-fills if `!playing`). |

---

## 4. Multi-Resolution Waveform Peak Cache (`p4_wav_peaks.h`)

Precomputes `512` signed `int8_t` min/max peak pairs (`1 KB` total) in `< 2 ms` so the UI renders zoomable waveforms at 60 FPS without scanning megabytes of PSRAM.

```c
#define P4_WAV_PEAKS_BINS 512

typedef struct {
    int8_t   min_v[P4_WAV_PEAKS_BINS]; /* Normalized min peak [-127 .. +127] */
    int8_t   max_v[P4_WAV_PEAKS_BINS]; /* Normalized max peak [-127 .. +127] */
    uint32_t src_frames;               /* Source sample length represented */
    bool     valid;
} p4_wav_peaks_t;

void p4_wav_peaks_build(p4_wav_peaks_t *pk, const float *pcm, uint32_t num_frames);

void p4_wav_peaks_draw(const p4_wav_peaks_t *pk, p4_ui_rect_t rect,
                       float view_start, float view_end,
                       float playhead_norm,
                       const uint32_t *slice_starts, uint8_t num_slices,
                       int active_slice, uint16_t wave_col);
```

| Parameter | Type & Range | Purpose |
| :--- | :--- | :--- |
| `pk` | `p4_wav_peaks_t *` | Destination/source `1 KB` peak cache struct. Call `build()` once on Core 0 after loading or editing `pcm`. |
| `rect` | `p4_ui_rect_t` | Target `{x, y, w, h}` rectangle on the active RGB565 framebuffer. |
| `view_start`, `view_end` | `float` (`0.0 .. 1.0`, `view_start < view_end`) | Normalized horizontal zoom window (use `0.0f, 1.0f` for full sample). |
| `playhead_norm` | `float` (`0.0 .. 1.0`, or `< 0` to hide) | Draws a vertical live playhead cursor across `rect`. |
| `slice_starts`, `num_slices` | `const uint32_t *`, `uint8_t` | Optional array of slice start frame indices (pass `NULL, 0` to omit slice markers). |
| `active_slice` | `int` (`-1` = none, `0..num_slices-1`) | Shades the active slice region `[slice_starts[active_slice] .. next_slice)`. |
| `wave_col` | `uint16_t` (RGB565) | Waveform body fill color (e.g., `p4_rgb565(56, 189, 248)`). |

---

## 5. Performance Loop FX (`p4_loop_fx.h`)

Provides SP-404 / DJ-style performance FX backed by a PSRAM stereo ring (`P4_STUTTER_BUF_FRAMES = 24576` = `512 ms` @ `48 kHz` ≈ `192 KB` stereo).

```c
typedef enum {
    P4_STUTTER_OFF = 0,
    P4_STUTTER_1_4,   /* Quarter-note repeat */
    P4_STUTTER_1_8,   /* Eighth-note repeat */
    P4_STUTTER_1_16,  /* Sixteenth-note repeat */
    P4_STUTTER_1_32,  /* 32nd-note glitch roll */
    P4_STUTTER_1_64,  /* 64th-note metallic buzz roll */
} p4_stutter_div_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `bool p4_loop_fx_init(p4_loop_fx_t *fx, float sample_rate)` | Core 0 | Allocates stereo `24576`-frame PSRAM ring (`stut_l`/`stut_r`), initializes defaults (`120 BPM`). Returns `false` if PSRAM allocation fails. |
| `void p4_loop_fx_free(p4_loop_fx_t *fx)` | Core 0 | Frees `stut_l`/`stut_r` PSRAM buffers. |
| `void p4_loop_fx_set_bpm(p4_loop_fx_t *fx, float bpm)` | Core 0/1 | Updates tempo (`40..240 BPM`) used to calculate stutter loop lengths. |
| `void p4_loop_fx_set_stutter(p4_loop_fx_t *fx, p4_stutter_div_t div)` | Core 0/1 | Latches the most recent beat slice of length `div` and loops it seamlessly until `P4_STUTTER_OFF` is passed. |
| `void p4_loop_fx_set_tape_stop(p4_loop_fx_t *fx, bool engage, float brake_ms)` | Core 0/1 | `engage = true` smoothly decelerates stereo playback speed from `1.0 → 0.0` over `brake_ms` (`80..1200 ms`); `engage = false` spins back up. |
| `void p4_loop_fx_set_scrub(p4_loop_fx_t *fx, bool active, float norm_pos)` | Core 0 | Feeds normalized touch X coordinate (`0.0..1.0`) into an inertia-smoothed turntable scrub cursor (`active = false` releases). |
| `void p4_loop_fx_render_scrub_add(p4_loop_fx_t *fx, const float *pcm, uint32_t num_frames, float *out_l, float *out_r, uint32_t frames)` | Core 1 | When `scrub_active` or `ping_pong` is enabled, renders inertia-scrubbed or forward/backward ping-pong audio from `pcm` **additively** into `out_l`/`out_r`. |
| `void p4_loop_fx_process_bus(p4_loop_fx_t *fx, float *left, float *right, uint32_t frames)` | Core 1 | Processes any stereo bus **in place** through Beat-Repeat Stutter and Tape-Stop Vinyl Brake. |

---

## 6. Internal Bus Resampler (`p4_resample.h`)

Lock-free Core 1 bounce-to-PSRAM recorder that feeds directly into `p4_slicer`, `p4_timestretch`, or `p4_wav_peaks`.

```c
typedef enum {
    P4_RESAMP_IDLE = 0,
    P4_RESAMP_ARMED,     /* Waiting for |L| or |R| > threshold to start */
    P4_RESAMP_RECORDING, /* Capturing mono (L+R)*0.5 float32 frames into PSRAM */
    P4_RESAMP_DONE,      /* Capture finished — r->buf[0..captured_frames-1] ready */
} p4_resample_state_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `esp_err_t p4_resample_init(p4_resample_t *r, float sample_rate, float max_seconds)` | Core 0 | Allocates `max_frames = sample_rate * max_seconds` float32 samples in PSRAM (`4 s` @ `48 kHz` = `768 KB`). Returns `ESP_OK` or `ESP_ERR_NO_MEM`. |
| `void p4_resample_free(p4_resample_t *r)` | Core 0 | Frees `r->buf` PSRAM buffer. |
| `void p4_resample_start(p4_resample_t *r, float threshold)` | Core 0 | Resets `captured_frames = 0`. If `threshold <= 0.0f`, transitions straight to `P4_RESAMP_RECORDING`; if `threshold > 0.0f` (e.g., `0.03f`), enters `P4_RESAMP_ARMED` until audio exceeds `threshold`. |
| `void p4_resample_stop(p4_resample_t *r)` | Core 0 | Stops recording early and sets `state = P4_RESAMP_DONE`. |
| `void p4_resample_push(p4_resample_t *r, const float *left, const float *right, uint32_t frames)` | Core 1 | Lock-free IRAM-safe audio tap. Sums `0.5f * (left[i] + right[i])` into `r->buf` while recording and automatically transitions to `P4_RESAMP_DONE` when `captured_frames == max_frames`. |
| `float p4_resample_progress(const p4_resample_t *r)` | Core 0 | Returns `captured_frames / max_frames ∈ [0.0f, 1.0f]` for progress bar UI. |

---

## 7. Complete End-to-End Example (Resample → Edit → Auto-Slice → Play + Loop FX)

```c
static p4_resample_t  s_resamp;
static p4_slicer_t    s_slicer;
static p4_wav_peaks_t s_peaks;
static p4_loop_fx_t   s_loop_fx;

/* Core 0: called once when s_resamp.state transitions to P4_RESAMP_DONE */
static void on_resample_complete(void)
{
    uint32_t n = s_resamp.captured_frames;
    p4_sample_remove_dc(s_resamp.buf, n);
    p4_sample_normalize_peak(s_resamp.buf, n, 0.95f);
    p4_sample_fade_in(s_resamp.buf, n, 96, false);
    p4_sample_fade_out(s_resamp.buf, n, 128, true);

    p4_slicer_init(&s_slicer, s_resamp.buf, n, 48000.0f);
    p4_slicer_slice_transients(&s_slicer, 0.60f, 65.0f, 16, 1); /* 16 slices, MPC choke group 1 */
    p4_wav_peaks_build(&s_peaks, s_resamp.buf, n);
}

/* Core 1: hard-real-time audio callback */
static void render_cb(float *out_l, float *out_r, size_t nframes,
                      const p4_event_t *events, size_t num_events, void *ctx)
{
    memset(out_l, 0, nframes * sizeof(float));
    memset(out_r, 0, nframes * sizeof(float));

    for (size_t e = 0; e < num_events; e++) {
        if (events[e].type == P4_EVT_NOTE_ON && events[e].id >= 36 && events[e].id < 52) {
            p4_slicer_trigger(&s_slicer, (uint8_t)(events[e].id - 36), events[e].value);
        }
    }
    p4_slicer_render_add(&s_slicer, out_l, out_r, (uint32_t)nframes);
    p4_loop_fx_process_bus(&s_loop_fx, out_l, out_r, (uint32_t)nframes);
    p4_resample_push(&s_resamp, out_l, out_r, (uint32_t)nframes);
}
```

---

## Memory, Compute & Real-Time Optimization Caveats

| Module & Functions | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_sample_edit_*` (`remove_dc`, `normalize_peak`, `reverse`, `fade_*`, `crossfade_loop`, `resample`) | **Core 0 offline only** | Scans the entire PSRAM PCM buffer (`1–30 ms`) and mutates samples in place. Calling on Core 1 causes xruns; mutating while Core 1 reads causes clicks. | Stop/mute playback of the buffer, edit on Core 0, then rebuild `p4_wav_peaks_build()` before resuming. |
| `p4_slicer_slice_grid()` / `slice_transients()` | **Core 0 only** | `slice_transients()` scans the full PCM buffer with dual-window RMS + HF flux (`5–25 ms`). | Run only on user action (`AUTO SLICE` / sample load), never inside `render_cb`. |
| `p4_slicer_trigger()` / `render_add()` | Core 1 `render_cb` | `8` simultaneous voices reading PSRAM with pitch resampling ≈ `6–10%` Core 1. | Assign overlapping drum chops to the same `choke_grp` (e.g., `1`) so old voices cut off immediately. |
| `p4_timestretch_set()` / `process()` | Core 1 (`~4.2 KB` OLA work buffer) | WSOLA cross-correlation runs once per `512`-sample hop (`~8–14%` Core 1 when active). | Bypass when `stretch_ratio == 1.0f && pitch_semi == 0.0f`; run at most `1–2` concurrent WSOLA engines. |
| `p4_wav_peaks_build()` / `draw()` | **Core 0 only** (`1 KB` cache) | `build()` scans the full PCM buffer once (`< 2 ms`); `draw()` writes directly to RGB565 framebuffer. | Rebuild peaks **only** after loading/editing/resampling — never every UI frame. |
| `p4_loop_fx_*` | `init` Core 0 (**`~192 KB` PSRAM**); `process` Core 1 | `p4_loop_fx_init()` allocates `24576 × 2 × 4 B` in PSRAM. | Short-circuit when `stutter == OFF && !tape_stop && !scrub`; share one master `p4_loop_fx_t` on the output bus. |
| `p4_resample_*` | `init` Core 0 (**PSRAM**); `push` Core 1 | `p4_resample_init()` allocates `4 B/frame × max_frames` (`4 s` = `768 KB`). | Keep `max_seconds` to `2–6 s` so PSRAM stays plentiful for samples and framebuffers. |
