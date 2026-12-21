---
sidebar_position: 1
title: Layer 1 SDK Overview
---

# Layer 1 Native SDK (`sdk/layer1`)

The **Layer 1 SDK** (`sdk/layer1`) is a native C/C++20 ESP-IDF component designed for building ultra-low-latency, polyphonic synthesizers directly on the **ESP32-P4** (400 MHz dual-core RISC-V with PIE 128-bit SIMD and 32 MB PSRAM).

Unlike Layer 2 (which emulates M-VAVE FM-1 hardware constraints), Layer 1 exposes the **full floating-point & SIMD horsepower of the ESP32-P4**, letting you build modern wavetable, physical-modeling, granular, FM, or subtractive synths with:
- **Hard-real-time Core 1 audio** at 48 kHz / 64-frame blocks (**1.33 ms** buffer latency)
- **ESP-DSP PIE 128-bit SIMD** vector math, biquad filters, FIR, FFT, and oscillators
- **Unified Physical Hardware + Web UI Control Surface** (knobs, sliders, switches, buttons, encoders, pads, LEDs)
- **Class-compliant USB-MIDI 1.0 Host** (works with Akai MPK Mini Mk4 and any class-compliant controller)
- **Pluggable Virtual & Physical Display** (browser canvas today, MIPI-DSI/SPI display sink later)

## Component Layout

```text
sdk/layer1/
├── include/p4synth/
│   ├── p4_audio.h       # Core 1 ES8311 I2S DMA engine + SPSC event queue + stats
│   ├── p4_dsp.h         # ESP-DSP PIE 128-bit SIMD oscillators, filters, envelopes, FX
│   ├── p4_controls.h    # Physical hardware + Web UI widgets + LED feedback registry
│   ├── p4_display.h     # 240x240 RGB565 PSRAM framebuffer + pluggable display sinks
│   ├── p4_usb_midi.h    # USB-HS Host MIDI 1.0 driver (Rev 1.2 CH334 FS-hub mode)
│   └── p4_sdio_link.h   # P4 <-> C6 4-bit SDIO transport, RLE display, telemetry
├── audio/p4_audio.c
├── dsp/p4_dsp.c
├── controls/p4_controls.c
├── display/p4_display.c
├── midi/p4_usb_midi.c
├── net/p4_sdio_link.c
└── CMakeLists.txt
```

## Adding Layer 1 to Your ESP-IDF Project

In your project's top-level `CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
set(EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../../sdk/layer1")
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(my_p4_synth)
```

In `main/CMakeLists.txt`:

```cmake
idf_component_register(
    SRCS "main.c"
    REQUIRES layer1
)
```

## Minimal Complete Layer 1 Synth

```c
#include "p4synth/p4_audio.h"
#include "p4synth/p4_dsp.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_sdio_link.h"

static float s_cutoff = 0.6f;
static float s_phase = 0.0f;
static float s_freq  = 0.0f;

static void on_ctrl(uint16_t id, float value, p4_ctrl_source_t src, void *ctx)
{
    (void)src; (void)ctx;
    if (id == 100) s_cutoff = value;
}

static void IRAM_ATTR audio_cb(float *out_l, float *out_r, size_t nframes,
                               const p4_event_t *events, size_t num_events, void *ctx)
{
    (void)ctx;
    for (size_t e = 0; e < num_events; e++) {
        if (events[e].type == P4_EVT_NOTE_ON)  s_freq = p4_dsp_midi_to_hz(events[e].id);
        if (events[e].type == P4_EVT_NOTE_OFF) s_freq = 0.0f;
    }
    for (size_t i = 0; i < nframes; i++) {
        float s = (s_freq > 0.0f) ? (2.0f * s_phase - 1.0f) * 0.3f * s_cutoff : 0.0f;
        s_phase += s_freq / 48000.0f;
        if (s_phase >= 1.0f) s_phase -= 1.0f;
        out_l[i] = out_r[i] = s;
    }
}

void app_main(void)
{
    p4_display_init(240, 240);
    p4_controls_init("my-p4-synth", "layer1_native");
    p4_ctrl_desc_t cutoff = {
        .id = 100, .type = P4_CTRL_POT, .widget = P4_WIDGET_KNOB,
        .group = "Filter", .label = "Cutoff", .default_value = 0.6f, .midi_cc = 74,
    };
    p4_ctrl_register(&cutoff);
    p4_controls_set_callback(on_ctrl, NULL);

    p4_audio_config_t acfg = P4_AUDIO_CONFIG_DEFAULT();
    p4_audio_init(&acfg, audio_cb, NULL);
    p4_audio_start();

    p4_usb_midi_start(NULL, NULL);
    p4_sdio_link_start();
}
```

See the reference 8-voice polyphonic synth in `firmware/p4-base/main/main.c` for a full production example with ESP-DSP biquad filtering, ADSR envelopes, voice stealing, and live oscilloscope rendering.
