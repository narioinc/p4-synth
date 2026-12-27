---
sidebar_position: 2
title: Audio Engine (p4_audio.h)
---

# Hard-Real-Time Audio Engine (`p4_audio.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_audio.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_audio.h)  
**Source**: [`sdk/layer1/audio/p4_audio.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/audio/p4_audio.c) & [`sdk/layer1/audio/es8311_codec.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/audio/es8311_codec.c)

`p4_audio.h` owns the ESP32-P4 **Core 1** real-time audio thread (`p4_audio_rt`), the I2S0 32-bit stereo DMA pipeline to the onboard **ES8311** Hi-Fi DAC/ADC, and the **NS4150B** speaker power amplifier (`GPIO53`).

---

## Core 1 DSP Timing & Math Fundamentals

For a block of `N` stereo frames at sample rate `Fs` on the 400 MHz ESP32-P4:

```text
Block Period:            T_block = N / Fs              = 64 / 48000 = 1.333 ms
CPU Cycle Budget / Block: cycles = (400,000,000 * N) / Fs = 533,333 cycles
```

All stereo float32 buffers (`left`, `right`, `in_left`, `in_right`) are allocated in internal HP L2 SRAM with `DRAM_ATTR __attribute__((aligned(16)))` so **ESP-DSP PIE 128-bit SIMD** vector loads (`q0..q7`, 4 × `float32` per cycle) never fault or stall on PSRAM cache misses.

---

## Configuration & Telemetry Types

### `p4_audio_config_t`

| Field | Type & Valid Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `sample_rate` | `uint32_t` (`48000` or `44100`) | Sets the Nyquist limit (`Fs / 2 = 24 kHz` or `22.05 kHz`) and programs I2S0 master clock `MCLK = 256 * Fs` (`12.288 MHz` or `11.2896 MHz`) for the ES8311 internal fractional PLL. Use `48000` for native Layer 1 synths and `44100` for bit-exact Layer 2 FM-1 parity. |
| `block_frames` | `uint16_t` (`32`, `64`, or `128`, `<= 128`) | Controls the latency-vs-overhead tradeoff. `64` frames yields `1.33 ms` latency per DMA descriptor (`4` descriptors = `5.33 ms` total pipeline) while amortizing per-block filter coefficient updates and PIE SIMD loop setup over 16 four-wide vector iterations. |
| `volume_pct` | `uint8_t` (`0..100`) | Maps linearly to the ES8311's 8-bit logarithmic DAC attenuator (`0x00` = `-95.5 dB` mute, `0xBF` = `0.0 dB` full-scale). Keeping the digital audio path at `[-1.0, +1.0]` and attenuating in the ES8311 preserves full 24-bit dynamic range and minimizes quantization noise floor. |
| `enable_speaker_pa` | `bool` | Drives `GPIO53` HIGH to wake the onboard **NS4150B** Class-D speaker amp. On Waveshare Rev 1.2, plugging a 3.5 mm TRS headset physically opens the jack detect switch and hardware-mutes the speaker automatically. |
| `enable_audio_in` | `bool` | When `true`, allocates a full-duplex I2S0 RX DMA channel on `GPIO11` (`I2S DIN`) synchronized to the exact same BCLK/LRCK/MCLK clock domain as TX — eliminating sample-rate drift for live vocoders, guitar FX, and samplers. |
| `render_cb` | `p4_audio_render_cb_t` | Function pointer invoked once per DMA block on Core 1. Must be `IRAM_ATTR`-safe, non-blocking, and free of heap allocations. |
| `user_ctx` | `void *` | Opaque pointer to the synth's engine state struct passed untouched into every `render_cb` call, avoiding global singletons when running multiple engines. |

### `p4_audio_render_cb_t` Callback Arguments

```c
typedef void (*p4_audio_render_cb_t)(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    void *user_ctx
);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `left` | `float *` (16-byte aligned, `[-1.0, +1.0]`) | Pre-zeroed left-channel output buffer of length `num_frames`. Normalized float32 lets filters, oscillators, and mixers operate without fixed-point scaling overflow; `p4_audio.c` clamps `NaN`/`Inf` (`isfinite()`) and scales by `2147483520.0f` into signed 32-bit I2S words. |
| `right` | `float *` (16-byte aligned, `[-1.0, +1.0]`) | Pre-zeroed right-channel output buffer for true stereo panning, ping-pong delays, and FDN reverbs. |
| `num_frames` | `size_t` (`32`, `64`, or `128`) | Exact number of stereo sample frames to synthesize in this callback invocation. Always loop `0 .. num_frames - 1` rather than hardcoding `64` so the synth stays portable across latency configurations. |
| `events` | `const p4_event_t *` | Contiguous array of up to `64` MIDI/control events atomically drained from the Core 0 → Core 1 SPSC ring buffer at the start of this block. Processing them here guarantees zero mutex contention with Core 0. |
| `num_events` | `size_t` (`0..64`) | Number of valid entries in `events` for this block. |
| `user_ctx` | `void *` | The `user_ctx` pointer registered in `p4_audio_config_t`. |

---

## Function-Level API Reference

### `p4_audio_init()`
```c
esp_err_t p4_audio_init(const p4_audio_config_t *config);
```
Initializes I2S0 master clocks, DMA descriptors, and the ES8311 codec over I2C0 (`0x18`).

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `config` | `const p4_audio_config_t *` (non-NULL) | Supplies sample rate, DMA block size, codec volume, PA/line-in flags, and render callback. Validated for `1 <= block_frames <= P4_AUDIO_MAX_BLOCK_FRAMES` before allocating DMA channels so out-of-bounds buffer writes are impossible. |

- **Returns**: `ESP_OK`, `ESP_ERR_INVALID_ARG`, or I2C/I2S driver error.
- **Execution Context**: Core 0 startup only (before `p4_audio_start()`).

---

### `p4_audio_start()` & `p4_audio_stop()`
```c
esp_err_t p4_audio_start(void);
esp_err_t p4_audio_stop(void);
```
Spawns or stops the Core 1 real-time task (`p4_audio_rt`, 8 KB stack, `configMAX_PRIORITIES - 1`, pinned strictly to Core 1 so Core 0 Wi-Fi/SDIO/USB interrupts can never preempt audio synthesis). No parameters.

---

### `p4_audio_set_volume()`
```c
esp_err_t p4_audio_set_volume(uint8_t volume_pct);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `volume_pct` | `uint8_t` (`0..100`) | Sets the ES8311 hardware DAC volume register over I2C (`0` = muted, `100` = `0 dB`). Controlling master loudness in the DAC rather than multiplying float32 samples by a tiny gain preserves full 24-bit SNR at low listening volumes. |

- **Thread Safety**: Safe to call from Core 0 control callbacks; **never** call from Core 1 `render_cb` (uses I2C).

---

### `p4_audio_set_speaker_pa()`
```c
esp_err_t p4_audio_set_speaker_pa(bool enable);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `enable` | `bool` | Drives `GPIO53` (`1` = NS4150B speaker amplifier enabled, `0` = shutdown/low-power mute). Useful for silent headphone-only studio modes or click-free power transitions. |

---

### `p4_audio_set_gain()` & `p4_audio_get_gain()`
```c
void  p4_audio_set_gain(float gain);
float p4_audio_get_gain(void);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `gain` | `float` (`0.25 .. 6.0`, default `2.2`) | Pre-DAC software output boost applied before 32-bit I2S scaling. When `gain > 1.01`, Core 1 applies smooth `tanhf(sample * gain)` soft saturation so polyphonic chords remain loud and punchy on the onboard speaker without hard digital clipping. |

---

### `p4_audio_post_event()`
```c
bool p4_audio_post_event(const p4_event_t *evt);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `evt` | `const p4_event_t *` (non-NULL) | Event struct copied by value into the 256-slot lock-free SPSC ring buffer (`p4_ringbuf.h`). Copying by value ensures Core 0 can immediately reuse stack memory while Core 1 reads safely on the next 1.33 ms audio block boundary. |

- **Returns**: `true` if enqueued, `false` if the 256-slot queue is full.

---

### `p4_audio_get_stats()`
```c
void p4_audio_get_stats(p4_audio_stats_t *out);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `out` | `p4_audio_stats_t *` (non-NULL) | Destination struct receiving `cpu_load_pct` (measured via RISC-V `esp_cpu_get_cycle_count()` divided by `block_budget_cycles`), `cpu_peak_pct`, stereo peak levels `peak_l`/`peak_r`, `blocks_rendered`, and DMA `xruns`. |

---

### `p4_audio_in_left()` & `p4_audio_in_right()`
```c
const float *p4_audio_in_left(void);
const float *p4_audio_in_right(void);
```
Returns pointers to the current block's 16-byte aligned ES8311 ADC stereo float32 input buffers (`[-1.0, +1.0]`, scaled by `1 / 2^31` from 32-bit I2S RX words). Valid inside Core 1 `render_cb` when `enable_audio_in == true`.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_audio_init()` | Core 0 startup only | Allocates I2S DMA descriptors and static SRAM audio buffers; setting `enable_audio_in = true` doubles DMA descriptor SRAM and bus bandwidth even if line-in is unused. | Keep `enable_audio_in = false` unless building a sampler/vocoder; use `block_frames = 64` (`1.33 ms`, `533k` cycles) as the sweet spot between latency and PIE SIMD amortization (`32` frames doubles per-block overhead). |
| `p4_audio_start()` / `stop()` | Core 0 only | Spawns an `8 KB` Core 1 stack at `configMAX_PRIORITIES - 1`. Large local arrays inside `render_cb` (e.g. `float tmp[1024]` = `4 KB`) will blow the `8 KB` stack and trigger a panic. | Keep all scratch/state buffers in `static DRAM_ATTR` (hot) or PSRAM (large), never on the `render_cb` stack. |
| `render_cb` | **Core 1 Hard-RT** | Must complete strictly under `1.333 ms` (`533,333` cycles @ 48 kHz / 64 frames). Calling `malloc`, `free`, `ESP_LOGI`, `printf`, FreeRTOS mutexes, I2C, or SD/Flash reads inside `render_cb` causes immediate DMA xruns (crackles/pops). | Target `< 70%` `cpu_load_pct` (leaving `30%` headroom for voice peaks). Hoist all `sinf`/`cosf`/`tanf`/`powf` coefficient math to once-per-block or on-event updates, and use `p4_fastmath.h` inside per-sample loops. |
| `p4_audio_set_volume()` / `set_speaker_pa()` | Core 0 only | Performs blocking I2C0 transactions (`GPIO 7/8`) shared with GT9271 touch and MCP23017s. Calling every UI frame (30 Hz) stalls touch & encoder scans. | Rate-limit or only call when the quantized integer `volume_pct` (`0..100`) actually changes. |
| `p4_audio_set_gain()` / `get_gain()` | Core 0 or 1 | When `gain > 1.01`, Core 1 runs `tanhf()` on every output sample (`128` calls/block). | Keep `gain <= 1.0` if your synth already has its own master limiter (`p4_comp_process_block`), avoiding double soft-clipping CPU cost. |
| `p4_audio_post_event()` | Core 0 (single producer) | Non-blocking, `255`-item cap. Flooding it from a tight loop (e.g. raw unthrottled touch `MOVE` or continuous CC spam) can drop `NOTE_ON`/`NOTE_OFF` events. | Deduplicate unchanged parameter values on Core 0 before posting; coalesce rapid knob/slider drags to one event per `5–10 ms`. |
| `p4_audio_get_stats()` | Core 0 telemetry | Lightweight atomic/struct read; safe at `5–30 Hz`. | Watch `xruns` and `cpu_peak_pct` during 8-voice chord stress tests — any `xruns > 0` means a Core 1 deadline slip or PSRAM cache thrash. |
| `p4_audio_in_left()` / `right()` | Core 1 `render_cb` only | Pointers are only valid when `enable_audio_in == true` and only for the duration of the current `render_cb` call. | Copy into your own PSRAM ring buffer if you need history (e.g. granular/looper); never cache the returned pointer across blocks. |
