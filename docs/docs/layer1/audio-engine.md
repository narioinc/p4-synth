---
sidebar_position: 2
title: Real-Time Audio Engine (p4_audio.h)
---

# Real-Time Audio Engine (`p4_audio.h`)

`p4_audio` drives the onboard **ES8311** stereo codec over **I2S0** and **I2C0** and runs your synthesizer's DSP render callback on **ESP32-P4 Core 1** at the highest FreeRTOS priority (`configMAX_PRIORITIES - 1`).

## Hardware & Timing Guarantees

- **Dedicated Core 1 Execution**: Wi-Fi/SDIO (`p4_sdio_link`), USB-MIDI (`p4_usb_midi`), SD card I/O (`p4_sdcard`), and UI rendering all execute on **Core 0**, leaving **Core 1** 100% dedicated to audio rendering.
- **DMA Block Latency**: Default `64` stereo frames @ `48,000 Hz` = **`1.33 ms`** per block (4 DMA descriptors).
- **16-Byte Aligned L2 SRAM Work Buffers**: `left[]` and `right[]` passed to your callback live in internal HP L2 SRAM aligned to 16 bytes — directly compatible with **ESP-DSP PIE 128-bit SIMD** vector routines.
- **Automatic `NaN` & Range Protection**: `p4_audio` clamps every output sample with `isfinite()` protection (`NaN` → `0.0f`, `[-1.0, +1.0]`) before converting to 32-bit signed I2S stereo PCM.
- **Headphone & Onboard Speaker PA**: Setting `.enable_speaker_pa = true` drives `GPIO53` high to enable the onboard **NS4150B** Class-D speaker amplifier; the 3.5 mm jack's mechanical detect switch automatically mutes the speaker whenever headphones are plugged in.

---

## Data Types & Callback Signature

### `p4_audio_render_cb_t`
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
Executed on Core 1 for every DMA block.
- `left`, `right`: Zero-initialized stereo output buffers of length `num_frames` (16-byte aligned in internal SRAM).
- `events`, `num_events`: Up to 64 events popped lock-free from Core 0 since the previous block.
- **Hard Real-Time Rules**: Never call `malloc`/`free`, `printf`/`ESP_LOG*`, file I/O, or blocking mutexes inside this callback.

### `p4_audio_config_t`
```c
typedef struct {
    uint32_t sample_rate;         /* 48000 or 44100 Hz */
    uint16_t block_frames;        /* 32, 64, or 128 frames (max P4_AUDIO_MAX_BLOCK_FRAMES) */
    uint8_t volume_pct;           /* Initial ES8311 DAC volume 0..100 */
    bool enable_speaker_pa;       /* true = enable NS4150B speaker PA on GPIO53 */
    p4_audio_render_cb_t render_cb;
    void *user_ctx;
} p4_audio_config_t;
```

### `p4_audio_stats_t`
```c
typedef struct {
    float cpu_load_pct;     /* Instantaneous % of 400 MHz block cycle budget used */
    float cpu_peak_pct;     /* High-water mark DSP CPU load (%) */
    float peak_l;           /* Left channel block peak (0.0..1.0) */
    float peak_r;           /* Right channel block peak (0.0..1.0) */
    uint32_t blocks_rendered;
    uint32_t xruns;         /* I2S DMA underrun / timeout counter */
    uint32_t sample_rate;
    uint16_t block_frames;
} p4_audio_stats_t;
```

---

## Function Reference

### `p4_audio_init()`
```c
esp_err_t p4_audio_init(const p4_audio_config_t *config);
```
Configures I2S0 in standard Philips 32-bit stereo master mode (`MCLK = 256 × Fs`), initializes the ES8311 codec over I2C0 (`0x18`), sets initial DAC volume, and configures `GPIO53` (`NS4150B` PA).
- **Returns**: `ESP_OK`, or `ESP_ERR_INVALID_ARG` / I2C error if ES8311 is unreachable.

### `p4_audio_start()` / `p4_audio_stop()`
```c
esp_err_t p4_audio_start(void);
esp_err_t p4_audio_stop(void);
```
Spawns (`p4_audio_rt`, 8 KB stack, Core 1, max priority) or stops the Core 1 audio rendering task.

### `p4_audio_set_volume()`
```c
esp_err_t p4_audio_set_volume(uint8_t volume_pct);
```
Updates the ES8311 hardware DAC volume register (`0..100` mapped cleanly to `-95.5 dB .. 0 dB`). Safe to call from Core 0 control callbacks.

### `p4_audio_set_speaker_pa()`
```c
esp_err_t p4_audio_set_speaker_pa(bool enable);
```
Dynamically enables or mutes the onboard NS4150B speaker amplifier (`GPIO53`).

### `p4_audio_post_event()`
```c
bool p4_audio_post_event(const p4_event_t *evt);
```
Lock-free push of a MIDI or control event from Core 0 into Core 1's 256-slot SPSC event queue.
- **Returns**: `true` if queued, `false` if the queue is full.

### `p4_audio_get_stats()`
```c
void p4_audio_get_stats(p4_audio_stats_t *out);
```
Copies the latest `p4_audio_stats_t` snapshot for UI rendering and WebSocket telemetry.

### Full-Duplex ES8311 Line-In / Mic Capture (`enable_audio_in`)
Set `audio_cfg.enable_audio_in = true` to enable the ES8311 ADC on `I2S DIN = GPIO11` alongside DAC output. Inside your Core 1 `render_cb`, read the current block's 16-byte aligned stereo float32 input buffers directly:
```c
const float *in_l = p4_audio_in_left();
const float *in_r = p4_audio_in_right();
```
Ideal for live sampling, vocoding, and guitar/line-in stereo FX processing.

---

## Complete C Usage Example

```c
static void IRAM_ATTR my_synth_cb(float *l, float *r, size_t n,
                                  const p4_event_t *ev, size_t nev, void *ctx)
{
    my_state_t *st = (my_state_t *)ctx;
    for (size_t e = 0; e < nev; e++) {
        if (ev[e].type == P4_EVT_NOTE_ON)  trigger_voice(st, ev[e].id, ev[e].value);
        if (ev[e].type == P4_EVT_NOTE_OFF) release_voice(st, ev[e].id);
    }
    render_voices(st, l, r, n);
}
```
