---
sidebar_position: 1
title: Layer 1 SDK Overview (p4synth.h)
---

# Layer 1 Native SDK (`p4synth.h`)

The **Layer 1 Native SDK** (`sdk/layer1`) is a modular C/C++20 ESP-IDF component that exposes the full hardware capabilities of the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Blue PCB, Rev 1.2)** for building ultra-low-latency, multi-track synthesizers.

Use the dedicated **Layer 1 SDK** sidebar on the left to inspect every module's per-argument DSP, mathematical, and hardware rationale:
- **Audio & DSP Core**: [Audio Engine (`p4_audio.h`)](./audio-engine) • [USB Audio Host & Live Guitar DSP (`p4_usb_audio_host.h`)](./usb-audio-guitar) • [Lock-Free Ring Buffer (`p4_ringbuf.h`)](./ringbuf-events) • [ESP-DSP Poly Synth (`p4_dsp.h`)](./dsp-poly)
- **Controls, Display & Touch**: [Control Surface & Widgets (`p4_controls.h`)](./controls-widgets) • [Physical Hardware Wiring](./controls-hardware) • [Display & Sinks (`p4_display.h`)](./display-graphics) • [Touch Input (`p4_touch.h`)](./touch-input)
- **MIDI, Storage & System**: [USB-MIDI & TRS UART MIDI](./usb-midi) • [microSD & Tape Recorder (`p4_sdcard.h`)](./sdcard-storage) • [4-Bit SDIO Link (`p4_sdio_link.h`)](./sdio-link) • [Multi-Slot Launcher & OTA (`p4_ota.h`)](./multi-slot-ota) • [Starter CLI & Examples](./starter-and-examples)

## Header Map

| Header | Subsystem | Primary Responsibility |
| :--- | :--- | :--- |
| `p4synth/p4synth.h` | Core Runtime | Board pinout constants, `p4synth_config_t`, SDK initialization |
| `p4synth/p4_audio.h` | Real-Time Audio | Core 1 I2S DMA engine, ES8311 codec, NS4150B speaker PA, stats |
| `p4synth/p4_usb_audio_host.h` | USB Audio Host | Native HS UAC 1.0/2.0 dry guitar/instrument capture + PI Hermite ASRC |
| `p4synth/p4_pitch_detect.h` | Pitch Tracking | Real-time 2×-decimated YIN fundamental pitch & MIDI note tracker (`75..1500 Hz`) |
| `p4synth/p4_physical.h` | Physical Modeling | Zero-alloc waveguide Bowed String, Blown Flute & Brass Bore engines |
| `p4synth/p4_ringbuf.h` | Cross-Core IPC | Lock-free SPSC `p4_event_t` queue (Core 0 → Core 1) |
| `p4synth/p4_dsp.h` | DSP & Poly Synth | ESP-DSP PIE 128-bit SIMD PolyBLEP synth, biquad, PSRAM delay |
| `p4synth/p4_controls.h` | Control Surface | Unified physical hardware + Web UI widgets + LED feedback |
| `p4synth/p4_display.h` | Display & 2D GFX | 240×240 RGB565 PSRAM framebuffer, 2D drawing, pluggable sinks |
| `p4synth/p4_usb_midi.h` | USB-MIDI 1.0 Host | Class-compliant USB-HS MIDI host (Rev 1.2 CH334 FS-hub mode) |
| `p4synth/p4_sdcard.h` | microSD Storage | SDMMC Slot 0 + LDO4, PSRAM WAV loader, Direct-to-SD Tape Recorder |
| `p4synth/p4_sdio_link.h` | C6 Radio Bridge | 4-bit SDIO link, PackBits RLE display stream, Wi-Fi provisioning |

---

## Board Hardware Constants (`p4synth.h`)

```c
#define P4SYNTH_VERSION_MAJOR 0
#define P4SYNTH_VERSION_MINOR 1
#define P4SYNTH_VERSION_PATCH 0

/* Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) ES8311 + NS4150B Pinout */
#define P4SYNTH_BOARD_I2S_MCLK_GPIO  13
#define P4SYNTH_BOARD_I2S_SCLK_GPIO  12
#define P4SYNTH_BOARD_I2S_LRCK_GPIO  10
#define P4SYNTH_BOARD_I2S_DOUT_GPIO   9
#define P4SYNTH_BOARD_I2S_DIN_GPIO   11
#define P4SYNTH_BOARD_I2C_SDA_GPIO    7
#define P4SYNTH_BOARD_I2C_SCL_GPIO    8
#define P4SYNTH_BOARD_PA_CTRL_GPIO   53  /* NS4150B speaker amp enable */
#define P4SYNTH_BOARD_ES8311_ADDR    0x18
```

---

## Data Types

### `p4synth_config_t`

```c
typedef struct {
    uint32_t sample_rate;   /* 48000 (Layer 1 native) or 44100 (Layer 2 FM-1 parity) */
    uint16_t block_frames;  /* 32, 64, or 128 stereo frames per DMA block */
    bool enable_speaker_pa; /* true = enable NS4150B speaker (auto-mutes on headset insert) */
} p4synth_config_t;

#define P4SYNTH_CONFIG_DEFAULT() { \
    .sample_rate = 48000,          \
    .block_frames = 64,            \
    .enable_speaker_pa = false,    \
}
```

---

## Function Reference

### `p4synth_init()`
```c
esp_err_t p4synth_init(const p4synth_config_t *config);
```
Initializes the Layer 1 SDK runtime, logs silicon/PSRAM status, and validates `sample_rate` and `block_frames`. Call this **first** inside `app_main()` before initializing `p4_audio`, `p4_display`, `p4_controls`, or `p4_sdio_link`.
- **Parameters**: `config` — pointer to `p4synth_config_t` (or `NULL` to use `P4SYNTH_CONFIG_DEFAULT()`).
- **Returns**: `ESP_OK` on success, `ESP_ERR_INVALID_ARG` if `block_frames` exceeds `P4_AUDIO_MAX_BLOCK_FRAMES` (`128`).

### `p4synth_version_string()`
```c
const char *p4synth_version_string(void);
```
Returns a static null-terminated version string (e.g., `"0.1.0"`).

---

## Recommended Boot Sequence in C Firmware

```c
void app_main(void)
{
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    /* 1. Display framebuffer in 32 MB PSRAM */
    ESP_ERROR_CHECK(p4_display_init(P4_DISPLAY_DEFAULT_W, P4_DISPLAY_DEFAULT_H));

    /* 2. Optional microSD card (non-fatal if absent) */
    p4_sd_init();

    /* 3. Unified Controls + Hardware Scanner */
    ESP_ERROR_CHECK(p4_controls_init("My Synth", "layer1_custom"));
    register_my_controls();
    p4_controls_set_callback(on_ctrl_changed, NULL);
    ESP_ERROR_CHECK(p4_controls_start_hw_scanner());

    /* 4. Hard-Real-Time Core 1 Audio Engine */
    p4_audio_config_t acfg = {
        .sample_rate = cfg.sample_rate,
        .block_frames = cfg.block_frames,
        .volume_pct = 95,
        .enable_speaker_pa = true,
        .render_cb = my_render_cb,
        .user_ctx = &my_synth,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    ESP_ERROR_CHECK(p4_audio_start());

    /* 5. Class-Compliant USB-MIDI 1.0 Host */
    p4_usb_midi_config_t mcfg = P4_USB_MIDI_CONFIG_DEFAULT();
    mcfg.event_cb = on_midi_event;
    ESP_ERROR_CHECK(p4_usb_midi_start(&mcfg));

    /* 6. 4-bit SDIO Link to ESP32-C6 Web UI & Virtual Display */
    ESP_ERROR_CHECK(p4_sdio_link_start());
}
```

---

## Master ESP32-P4 Memory & Compute Budget Cheat Sheet

| Resource | Hardware Limit | Safe Synth Target | Golden Rule |
| :--- | :--- | :--- | :--- |
| **Core 1 Audio Deadline** (`48 kHz`, `64` frames) | `1.333 ms` (`533,333` cycles) | `< 70%` avg (`< 85%` peak) | Zero `malloc`/`free`, zero mutexes, zero I2C/SD/Flash/log calls inside `render_cb`. |
| **Internal HP L2 SRAM** | `768 KB` total (`~420 KB` free at boot) | Keep `>= 100 KB` free | Put hot per-sample state, biquads, and `p4_event_queue_t` in SRAM; move wavetables, delays, reverbs, samples, and framebuffers to **PSRAM**. |
| **External PSRAM** | `32 MB` (shared with 7" DSI DMA) | Keep `<= 22 MB` allocated | Allocate once on Core 0 at startup via `heap_caps_malloc(..., MALLOC_CAP_SPIRAM)`. Avoid random-access PSRAM scatter inside >12 simultaneous voices while 7" DSI is active. |
| **Core 1 Task Stack (`p4_audio_rt`)** | `8 KB` | `< 2 KB` local stack usage | Never declare large local arrays (e.g. `float tmp[512]`) or engine structs on the stack — use `static DRAM_ATTR`. |
| **Control-Rate vs Audio-Rate Math** | `48,000 Hz` vs `750 Hz` | Hoist `tanf`/`sinf`/`cosf`/`powf` | Compute filter coefficients, tuning Hz, and modulation matrices **once per 64-frame block** (or on parameter change), never per sample. |
| **Shared I2C0 Bus (`GPIO 7/8`)** | `400 kHz` (ES8311 + GT9271 + MCP23017) | Core 0 only, deduplicated | Only write ES8311 volume/PA registers when the value actually changes; never touch I2C from Core 1. |
