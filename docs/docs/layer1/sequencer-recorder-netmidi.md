---
sidebar_position: 13
title: Sequencer, WAV Recorder & Wireless MIDI/OSC
---

# Euclidean P-Lock Sequencer, WAV Recorder & Wireless MIDI/OSC

**Headers**: [`p4_sequencer.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sequencer.h) • [`p4_recorder.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_recorder.h) • [`p4_net_midi.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_net_midi.h)

---

## 1. Elektron-Style 8-Track Euclidean P-Lock Sequencer (`p4_sequencer.h`)

Supports up to 8 independent polyrhythmic tracks (1–64 steps each), per-step **Parameter Locks (p-locks)**, trigger probability, 16th-note swing, and Bjorklund's Euclidean rhythm generator `E(pulses, steps, rotation)`.

```text
Euclidean Hit Condition:   hit(i) = ((i * pulses) % steps) < pulses
Swung Step Duration:       step_us = (15,000,000 / bpm) * (odd ? (1 - swing) : (1 + swing))
```

```c
void p4_seq_init(p4_sequencer_t *seq, float bpm, p4_seq_note_cb_t note_cb, void *ctx);
void p4_seq_set_running(p4_sequencer_t *seq, bool running);
void p4_seq_set_tempo(p4_sequencer_t *seq, float bpm, float swing);
void p4_seq_config_track(p4_sequencer_t *seq, uint8_t track, uint8_t length, uint8_t channel);
void p4_seq_set_step(p4_sequencer_t *seq, uint8_t track, uint8_t step, bool active, uint8_t note, uint8_t vel, uint8_t prob_pct, uint8_t ratchet);
void p4_seq_set_plock(p4_sequencer_t *seq, uint8_t track, uint8_t step, uint8_t slot, uint16_t ctrl_id, float value);
void p4_seq_euclidean(p4_sequencer_t *seq, uint8_t track, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t note, uint8_t vel);
void p4_seq_tick(p4_sequencer_t *seq, uint64_t now_us);
```
| Parameter | Type & Range | Musical / Logical Need |
| :--- | :--- | :--- |
| `track` | `uint8_t` (`0..7`) | Independent polyrhythmic track index (each track wraps modulo its own `length`). |
| `swing` | `float` (`0.0 .. 0.40`) | Delays odd 16th-note steps to create human groove without drifting master BPM. |
| `prob_pct` | `uint8_t` (`0..100`) | Trigger probability evaluated per step via fast LCG PRNG for generative evolving patterns. |
| `ctrl_id`, `value` | `uint16_t`, `float` (`0..1`) | Parameter Lock applied via `p4_ctrl_set_value()` immediately before the step's Note-On fires. |
| `pulses`, `steps`, `rotation` | `uint8_t` | Evenly distributes `pulses` across `steps` rotated by `rotation` (e.g. `E(5, 16, 0)` = Bossa Nova / Techno kick). |

---

## 2. Direct-to-SD Stereo 16-bit WAV Recorder (`p4_recorder.h`)

Records live stereo audio straight to `/sdcard/recordings/take_XXX.wav` with **zero Core 1 dropouts** using a lock-free 256 KB PSRAM ring buffer (~1.36 s buffer @ 48 kHz) drained in >= 4 KB SDMMC bursts on Core 0.

```c
esp_err_t p4_recorder_init(uint32_t sample_rate);
esp_err_t p4_recorder_start(const char *path_or_null);
esp_err_t p4_recorder_stop(void);
void      p4_recorder_push_block(const float *left, const float *right, size_t n);
void      p4_recorder_service(void);
float     p4_recorder_elapsed_sec(void);
```
| Parameter | Type & Range | Real-Time / Logical Need |
| :--- | :--- | :--- |
| `path_or_null` | `const char *` | Explicit WAV path, or `NULL` to auto-increment `/sdcard/recordings/take_001.wav .. take_999.wav`. |
| `left`, `right`, `n` | `const float *`, `size_t` | Called directly at the end of Core 1 `render_cb()`; converts float32 to clamped int16 into PSRAM lock-free. |
| `p4_recorder_service()` | — | Called in Core 0 main loop to flush accumulated PSRAM chunks to microSD; `p4_recorder_stop()` back-patches the exact 44-byte RIFF/WAVE header sizes. |

---

## 3. Wireless OSC, BLE-MIDI & RTP-MIDI Decoder (`p4_net_midi.h`)

Zero-dependency protocol parsers for wireless packets forwarded from the onboard **ESP32-C6 (Wi-Fi 6 + BLE 5.3)**:

```c
void   p4_net_midi_set_osc_cb(p4_osc_cb_t cb, void *user_ctx);
bool   p4_net_midi_parse_osc(const uint8_t *pkt, size_t len);
size_t p4_net_midi_parse_ble(const uint8_t *pkt, size_t len);
size_t p4_net_midi_parse_rtp(const uint8_t *pkt, size_t len);
```
| Parameter | Type & Range | Protocol / Logical Need |
| :--- | :--- | :--- |
| `pkt`, `len` | `const uint8_t *`, `size_t` | Raw OSC 1.0 UDP datagram (`/p4/ctrl/<id>`, `/p4/note/<n>`, or custom paths), BLE-MIDI 1.0 GATT payload (header + timestamp stripping), or RFC 6295 AppleMIDI/RTP-MIDI payload. |
| `cb`, `user_ctx` | `p4_osc_cb_t`, `void *` | Optional handler for custom OSC addresses (e.g. `/p4/bpm`, `/p4/scene`) from TouchOSC, Max/MSP, or PureData. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_seq_init()` / `tick()` / `set_step()` / `set_plock()` | **Core 0** (`~10 KB` SRAM for 8 tracks × 64 steps × p-locks) | Never allocate `p4_sequencer_t` on a task stack (`> 8 KB` overflows!). Calling `p4_seq_tick()` only at `30 Hz` (`33 ms`) introduces audible step jitter. | Allocate `static p4_sequencer_t` and drive `p4_seq_tick()` at `>= 250 Hz` (`2–4 ms` tick) on Core 0 (or sample-count steps on Core 1 for zero-jitter timing). |
| `p4_recorder_init()` / `start()` / `stop()` / `service()` vs `push_block()` | `push_block` = Core 1; all others = **Core 0** (**256 KB PSRAM**) | `p4_recorder_service()` MUST be called at least every `200–400 ms` on Core 0 while recording — if the `256 KB` PSRAM ring (`1.36 s` @ 48 kHz) fills up during a heavy SD/UI stall, audio frames will be dropped from the recording. | Call `p4_recorder_service()` in the Core 0 main loop (or dedicated low-priority writer task) and always call `p4_recorder_stop()` before rebooting so the WAV RIFF header is patched. |
| `p4_net_midi_parse_osc()` / `parse_ble()` / `parse_rtp()` | **Core 0 only** | Zero-allocation parsers, but uncontrolled OSC floods from TouchOSC sliders (`> 100 Hz` across 16 faders) can saturate `p4_audio_post_event()` (`255` slots). | Throttle/deduplicate identical incoming OSC float values before calling `p4_ctrl_set_value()`. |
