---
sidebar_position: 2
title: DSP & Real-Time Audio Engine
---

# DSP & Real-Time Audio Engine (`p4_audio.h` & `p4_dsp.h`)

## Core 1 Real-Time Audio Pipeline (`p4_audio.h`)

`p4_audio` owns the **ES8311** codec (configured over I2C `GPIO7`/`GPIO8` at address `0x18`) and the **I2S0** master peripheral (`MCLK=13, SCLK=12, LRCK=10, DOUT=9, DIN=11`).

- **Default Format**: `48,000 Hz`, 16-bit/24-bit stereo, **64 frames per block** (**1.33 ms** hardware buffer latency).
- **Dedicated Real-Time Task**: `p4_audio_task` is pinned to **Core 1** at FreeRTOS priority **20** so it is never preempted by Core 0 Wi-Fi, SDIO, USB-MIDI, or UI rendering.
- **Lock-Free SPSC Event Queue**: Core 0 producers (`p4_usb_midi`, `p4_controls`, `p4_sdio_link`) push `p4_event_t` structs (`P4_EVT_NOTE_ON`, `P4_EVT_NOTE_OFF`, `P4_EVT_CC`, `P4_EVT_PITCH_BEND`, `P4_EVT_CTRL`) via `p4_audio_post_event()`. Core 1 drains pending events into a stack array at the start of every 64-frame callback.

### Real-Time Telemetry (`p4_audio_stats_t`)

`p4_audio_get_stats(&stats)` reports live audio performance (automatically streamed to the Web UI header at 10 Hz):

| Field | Description |
| :--- | :--- |
| `cpu_load_pct` | Smoothed percentage of the 1.33 ms block budget consumed by your audio callback |
| `cpu_peak_pct` | Peak callback CPU load observed |
| `peak_l` / `peak_r` | Stereo output peak level (`0.0` to `1.0`) for Web UI L/R VU meters |
| `xruns` | Count of I2S DMA underruns (target: `0`) |
| `sample_rate` / `block_frames` | Active hardware sample rate and DMA block size |

### Audio Callback Rules
1. **Never allocate memory, take blocking mutexes, or log (`ESP_LOG*`)** inside the audio callback.
2. Mark hot DSP helpers with `IRAM_ATTR` when needed so flash cache misses cannot cause audio glitches.
3. Keep `cpu_load_pct` under ~70% to leave headroom for burst polyphony.

## ESP-DSP PIE 128-bit SIMD Primitives (`p4_dsp.h`)

ESP32-P4 includes **PIE (Processor Instruction Extensions)** — 128-bit SIMD vector instructions accelerated directly by Espressif's **`espressif/esp-dsp`** library. `p4_dsp.h` wraps ESP-DSP with synth-friendly APIs:

| Primitive | Function(s) | Backing Implementation |
| :--- | :--- | :--- |
| **Vector Mix / Scale / Add** | `p4_dsp_mix_add()`, `p4_dsp_scale()` | `dsps_mulc_f32` / `dsps_add_f32` (PIE SIMD) |
| **Biquad Filter (LPF/HPF/BPF)** | `p4_dsp_biquad_init()`, `p4_dsp_biquad_set_lpf()`, `p4_dsp_biquad_process()` | `dsps_biquad_gen_lpf_f32` + `dsps_biquad_f32` (PIE SIMD) |
| **Oscillators (PolyBLEP)** | `p4_dsp_osc_saw()`, `p4_dsp_osc_square()`, `p4_dsp_osc_sine()` | Anti-aliased PolyBLEP float32 |
| **ADSR Envelope** | `p4_dsp_adsr_init()`, `p4_dsp_adsr_gate()`, `p4_dsp_adsr_process()` | Per-sample exponential/linear state machine |
| **Soft-Clipper / Limiter** | `p4_dsp_softclip()` | Fast `tanhf` saturation to prevent digital harsh clipping |
| **MIDI Pitch Helper** | `p4_dsp_midi_to_hz(uint8_t note)` | 12-TET lookup (`A4 = 440.0 Hz`) |

### Volume & Headroom Control

```c
// Set ES8311 hardware DAC volume (0..100)
p4_audio_set_volume(85);
```

> **Tip**: Always apply gentle soft-clipping (`tanhf`) on your master bus before returning from the audio callback so high-polyphony chords saturate warmly instead of wrapping int16 DMA samples.
