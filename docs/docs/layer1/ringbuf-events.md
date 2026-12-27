---
sidebar_position: 3
title: Lock-Free Ring Buffer & Events (p4_ringbuf.h)
---

# Lock-Free SPSC Event Queue (`p4_ringbuf.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_ringbuf.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_ringbuf.h)

`p4_ringbuf.h` is a **header-only, wait-free Single-Producer Single-Consumer (SPSC)** ring buffer using C11 `<stdatomic.h>` acquire/release memory barriers. It is the sole communication bridge between **Core 0** (USB-MIDI, UART MIDI, Web UI controls, Touch) and **Core 1** (hard-real-time audio synthesis).

---

## Why Lock-Free SPSC Is Mandatory in Real-Time Audio

If Core 1 ever attempted to lock a FreeRTOS mutex held by Core 0 (while Core 0 is writing to SPI Flash, handling Wi-Fi packets, or drawing to the display), **priority inversion** would cause Core 1 to miss its `1.33 ms` I2S DMA deadline, producing audible clicks (`xruns`).

Because `P4_EVENT_QUEUE_SIZE = 256` is a power of two (`2^8`):
- Index wrap-around reduces to a single 1-cycle bitwise mask: `(idx + 1U) & (P4_EVENT_QUEUE_SIZE - 1U)` (zero integer division).
- `head` is mutated **only** by the producer (Core 0) with `memory_order_release`, guaranteeing the payload write `q->buf[head] = *evt` is globally visible in HP L2 SRAM before Core 1 observes the updated `head`.
- `tail` is mutated **only** by the consumer (Core 1) with `memory_order_release`, guaranteeing Core 1 finished reading `q->buf[tail]` before Core 0 can overwrite that slot.

---

## Data Structures

### `p4_event_t`

| Field | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `type` | `uint8_t` (`p4_event_type_t`) | Discriminates MIDI Note On/Off, Poly/Channel Aftertouch, CC, Program Change, Pitch Bend, Clock/Transport, and unified Layer 1 `P4_EVT_CTRL_VALUE` updates in a single cache-friendly 12-byte struct. |
| `channel` | `uint8_t` (`0..15`) | 0-indexed MIDI channel so multi-timbral grooveboxes (e.g., P4-NOVA tracks 0–3 or FM-1 6-track engines) can route notes to independent synth voices. |
| `id` | `uint16_t` | MIDI note number (`0..127`), MIDI CC number (`0..127`), or Layer 1 Control ID (`0..65535`). Using `uint16_t` allows synths to define hundreds of control IDs without colliding with 7-bit MIDI ranges. |
| `value` | `float` | Pre-normalized in Core 0 (`0.0..1.0` for velocity/CC/knobs, `-1.0..+1.0` for 14-bit pitch bend `(val14 - 8192) / 8192.0f`, signed detent delta for encoders). Pre-normalizing on Core 0 eliminates redundant integer-to-float divisions on Core 1. |
| `sample_offset` | `uint32_t` (`0..block_frames-1`) | Optional sub-block timing offset for sample-accurate note/parameter scheduling inside the next DMA block. |

---

## Function-Level API Reference

### `p4_event_queue_init()`
```c
static inline void p4_event_queue_init(p4_event_queue_t *q);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `q` | `p4_event_queue_t *` (non-NULL, DRAM) | Pointer to the queue instance to initialize. Resets atomic `head = 0` and `tail = 0` before either core starts accessing the queue. |

---

### `p4_event_queue_push()`
```c
static inline bool p4_event_queue_push(p4_event_queue_t *q, const p4_event_t *evt);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `q` | `p4_event_queue_t *` (non-NULL) | Target SPSC queue. Loads `head` relaxed (owned by producer) and `tail` with `memory_order_acquire` to check full condition `next == tail` (capacity = `255` live items). |
| `evt` | `const p4_event_t *` (non-NULL) | Source event copied by value into `q->buf[head]` prior to the release-store of `head`. |

- **Returns**: `true` on success, `false` if the ring buffer is full (never blocks).

---

### `p4_event_queue_pop()`
```c
static inline bool p4_event_queue_pop(p4_event_queue_t *q, p4_event_t *out);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `q` | `p4_event_queue_t *` (non-NULL) | Source SPSC queue. Loads `tail` relaxed (owned by consumer) and `head` with `memory_order_acquire` so all writes preceding the producer's release-store are visible. |
| `out` | `p4_event_t *` (non-NULL) | Destination struct populated with the oldest pending event before advancing `tail` with `memory_order_release`. |

- **Returns**: `true` if an event was popped, `false` if the queue is empty.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function | Core / Context | Memory & Compute Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_event_queue_init()` | Startup only (before Core 1 starts) | Non-atomic reset of `head`/`tail`. Calling while either core is active corrupts queue indices. | Allocate `p4_event_queue_t` (`~3.1 KB`) in internal DRAM (`static`), never in PSRAM (atomic acquire/release on PSRAM stalls the cache bus). |
| `p4_event_queue_push()` | **Single Producer Only** (Core 0) | Strictly SPSC — concurrent pushes from two Core 0 tasks (e.g. USB-MIDI task + WebUI SDIO task) without a producer-side lock can race on `head`. | Route all Core 0 sources through `p4_audio_post_event()` (or serialize Core 0 producers), and always check the `bool` return value so dropped `NOTE_OFF` events don't cause stuck notes. |
| `p4_event_queue_pop()` | **Single Consumer Only** (Core 1) | Drains up to `64` events per `1.33 ms` block (`p4_audio.c`). Leaving stale events unpopped overflows the `255`-slot ring in `< 6 ms` under dense MIDI streams. | Always process the entire `events[0..num_events-1]` array inside `render_cb` in O(1) per event — never trigger heavy preset/WAV disk loads inside the event switch. |
