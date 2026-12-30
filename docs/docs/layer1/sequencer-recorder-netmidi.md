---
sidebar_position: 13
title: Sequencer, WAV Recorder & Wireless MIDI/OSC
---

# Euclidean P-Lock Sequencer, Direct-to-SD WAV Recorder & Wireless MIDI/OSC

Three sequencing, recording, and wireless-protocol modules in **Layer 1 (`sdk/layer1`)**:

| Header | Core / Memory | Responsibility |
| :--- | :--- | :--- |
| [`p4_sequencer.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sequencer.h) | Core 0 (`~10 KB` SRAM) | 8-track polyrhythmic step sequencer (`1..64` steps/track), swing, probability, ratchets, Bjorklund Euclidean fill, & 2 p-locks/step |
| [`p4_recorder.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_recorder.h) | Push Core 1 • Drain Core 0 (`256 KB` PSRAM) | Lock-free 16-bit stereo WAV direct-to-SD recorder with automatic RIFF/WAVE header patching |
| [`p4_net_midi.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_net_midi.h) | Core 0 (zero alloc) | OSC 1.0 UDP, BLE-MIDI 1.0 GATT, and AppleMIDI / RTP-MIDI (RFC 6295) decoders |

---

## 1. Elektron-Style 8-Track Euclidean P-Lock Sequencer (`p4_sequencer.h`)

Supports up to **`8` independent polyrhythmic tracks**, each with its own step count (`1..64`), MIDI channel (`0..15`), mute flag, per-step trigger probability (`0..100%`), sub-step ratchets (`1..4`), and up to **`2` Parameter Locks (`p-locks`) per step**.

```text
Euclidean Hit Condition:   hit(i) = ((i * pulses) % steps) < pulses
Swung Step Duration:       step_us = (15,000,000 / bpm) * (odd ? (1 - swing) : (1 + swing))
```

### Constants, Callback & Data Structures
```c
#define P4_SEQ_MAX_TRACKS 8
#define P4_SEQ_MAX_STEPS  64
#define P4_SEQ_MAX_PLOCKS 2

typedef struct {
    bool     enabled;
    uint16_t ctrl_id; /* Target p4_controls ID */
    float    value;   /* Normalized value [0.0 .. 1.0] applied before Note-On */
} p4_seq_plock_t;

typedef struct {
    bool           active;
    uint8_t        note;        /* MIDI note [0 .. 127] */
    uint8_t        velocity;    /* MIDI velocity [1 .. 127] */
    uint8_t        gate_pct;    /* Gate length [10 .. 100 % of step] */
    uint8_t        prob_pct;    /* Trigger probability [0 .. 100 %] */
    uint8_t        ratchet;     /* Sub-triggers per step [1 .. 4] */
    p4_seq_plock_t plocks[P4_SEQ_MAX_PLOCKS];
} p4_seq_step_t;

typedef struct {
    uint8_t       length;       /* Polyrhythmic step count [1 .. 64], default 16 */
    uint8_t       channel;      /* Output MIDI channel [0 .. 15] */
    bool          muted;
    uint8_t       cur_step;     /* Current live step index */
    p4_seq_step_t steps[P4_SEQ_MAX_STEPS];
} p4_seq_track_t;

typedef void (*p4_seq_note_cb_t)(uint8_t track, bool on, uint8_t ch, uint8_t note, float vel, void *ctx);
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `void p4_seq_init(p4_sequencer_t *seq, float bpm, p4_seq_note_cb_t note_cb, void *ctx)` | Initializes `seq` (allocate `static p4_sequencer_t` — `~10 KB`), sets initial `bpm` (`40..240`), configures all 8 tracks to 16 steps, and stores `note_cb` + `ctx`. |
| `void p4_seq_set_running(p4_sequencer_t *seq, bool running)` | Starts (`true`) or stops (`false`) playback, resetting `last_step_us` cleanly on start. |
| `void p4_seq_set_tempo(p4_sequencer_t *seq, float bpm, float swing)` | Sets `bpm` (`40.0 .. 240.0`) and odd-16th `swing` (`0.0` straight .. `0.40` heavy groove). |
| `void p4_seq_config_track(p4_sequencer_t *seq, uint8_t track, uint8_t length, uint8_t channel)` | Sets track `0..7` polyrhythmic step length (`1..64`) and output MIDI channel (`0..15`). |
| `void p4_seq_set_step(p4_sequencer_t *seq, uint8_t track, uint8_t step, bool active, uint8_t note, uint8_t vel, uint8_t prob_pct, uint8_t ratchet)` | Programs step `0..63` on `track`: `active`, MIDI `note` (`0..127`), `vel` (`1..127`), `prob_pct` (`0..100`), and `ratchet` (`1..4` sub-triggers). |
| `void p4_seq_set_plock(p4_sequencer_t *seq, uint8_t track, uint8_t step, uint8_t slot, uint16_t ctrl_id, float value)` | Attaches a parameter lock in `slot` (`0` or `1`) on `(track, step)` that calls `p4_ctrl_set_value(ctrl_id, value, ...)` right before the step's Note-On fires. |
| `void p4_seq_euclidean(p4_sequencer_t *seq, uint8_t track, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t note, uint8_t vel)` | Sets track length to `steps` (`1..64`) and distributes `pulses` hits evenly via Bjorklund's algorithm rotated by `rotation` steps, all at `note`/`vel`. |
| `void p4_seq_tick(p4_sequencer_t *seq, uint64_t now_us)` | Advances the clock using `esp_timer_get_time()`. Call every `2..4 ms` on Core 0. Fires p-locks and `note_cb()` on each active step passing its `prob_pct` roll. |

---

## 2. Direct-to-SD Stereo 16-Bit WAV Recorder (`p4_recorder.h`)

Records live stereo float32 audio directly to `/sdcard/recordings/take_XXX.wav` with **zero Core 1 dropouts** using a lock-free **`256 KB` PSRAM ring buffer** (`~1.36 s` @ `48 kHz`) drained in `>= 4 KB` SDMMC bursts on Core 0.

| Function | Core | Arguments & Return Value |
| :--- | :-: | :--- |
| `esp_err_t p4_recorder_init(uint32_t sample_rate)` | Core 0 | Allocates the `256 KB` PSRAM ring buffer and stores `sample_rate` (`48000` or `44100`). Returns `ESP_OK` or `ESP_ERR_NO_MEM`. |
| `esp_err_t p4_recorder_start(const char *path_or_null)` | Core 0 | Opens a new WAV file and writes a placeholder 44-byte RIFF/WAVE header. Pass an explicit path (e.g., `"/sdcard/recordings/jam.wav"`) or `NULL` to auto-number `/sdcard/recordings/take_001.wav .. take_999.wav`. |
| `esp_err_t p4_recorder_stop(void)` | Core 0 | Flushes all remaining buffered audio from PSRAM to microSD, seeks to byte `0` to back-patch exact RIFF & `data` chunk sizes, and closes the file. |
| `bool p4_recorder_is_recording(void)` | Core 0/1 | Returns `true` while actively recording. |
| `void p4_recorder_push_block(const float *left, const float *right, size_t n)` | Core 1 | Called at the end of `render_cb()`; clamps `left`/`right` `[-1..+1]` to `int16_t` interleaved stereo and pushes into the PSRAM ring lock-free (zero disk I/O). |
| `void p4_recorder_service(void)` | Core 0 | Drains accumulated PCM chunks from PSRAM to microSD. Call at least every `200–400 ms` while recording. |
| `float p4_recorder_elapsed_sec(void)` | Core 0 | Returns total recorded duration in seconds for the active or last take. |

---

## 3. Wireless OSC, BLE-MIDI & RTP-MIDI Decoder (`p4_net_midi.h`)

Zero-allocation protocol parsers for wireless packets forwarded from the onboard **ESP32-C6 (Wi-Fi 6 + BLE 5.3)**:

```c
typedef void (*p4_osc_cb_t)(const char *address, float value, void *user_ctx);
```

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_net_midi_set_osc_cb(p4_osc_cb_t cb, void *user_ctx)` | Core 0 | Registers an optional fallback handler for custom OSC addresses (e.g., `/p4/bpm`, `/p4/scene`) from TouchOSC, Max/MSP, or PureData. |
| `bool p4_net_midi_parse_osc(const uint8_t *pkt, size_t len)` | Core 0 | Parses an OSC 1.0 UDP datagram (big-endian float `'f'` and int32 `'i'` arguments). Built-in routes: `"/p4/ctrl/<id>"` → `p4_ctrl_set_value(id, val, P4_CTRL_SRC_WEBUI)`, `"/p4/note/<num>"` → `p4_audio_post_event(NOTE_ON / NOTE_OFF)`. Returns `true` if valid. |
| `size_t p4_net_midi_parse_ble(const uint8_t *pkt, size_t len)` | Core 0 | Strips BLE-MIDI 1.0 GATT header + 13-bit timestamps and dispatches decoded MIDI messages via `p4_audio_post_event()`. Returns count of decoded messages. |
| `size_t p4_net_midi_parse_rtp(const uint8_t *pkt, size_t len)` | Core 0 | Decodes AppleMIDI / RTP-MIDI (RFC 6295) command sections and posts MIDI events to Core 1. Returns count of decoded messages. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_seq_*` | **Core 0** (`~10 KB` SRAM) | Never allocate `p4_sequencer_t` on a task stack (`> 8 KB` overflows!). Calling `p4_seq_tick()` only at `30 Hz` (`33 ms`) adds audible step jitter. | Allocate `static p4_sequencer_t` and drive `p4_seq_tick()` at `>= 250 Hz` (`2–4 ms` tick) on Core 0. |
| `p4_recorder_*` | `push_block` Core 1; rest **Core 0** (`256 KB` PSRAM) | `p4_recorder_service()` must run at least every `200–400 ms` while recording or the `1.36 s` ring overflows and drops frames. | Service in the Core 0 main loop (or dedicated low-priority writer task) and always call `p4_recorder_stop()` before rebooting so the WAV header is valid. |
| `p4_net_midi_*` | **Core 0 only** | Unthrottled TouchOSC multi-fader floods (`> 100 Hz` × 16 sliders) can fill the `255`-slot Core 1 event queue. | Deduplicate unchanged incoming OSC float values before calling `p4_ctrl_set_value()`. |
