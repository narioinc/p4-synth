---
sidebar_position: 3
title: Lock-Free Event Ring (p4_ringbuf.h)
---

# Lock-Free Event Ring (`p4_ringbuf.h`)

`p4_ringbuf.h` provides a **zero-lock, C11 atomic Single-Producer / Single-Consumer (SPSC) ring buffer** used to pass normalized MIDI, control, and transport events from Core 0 (USB-MIDI, Web UI, hardware scanner) to Core 1 (hard-real-time audio callback) without ever taking a mutex.

## Event Types (`p4_event_type_t`)

| Enum | Value | `id` Field | `value` Field |
| :--- | :--- | :--- | :--- |
| `P4_EVT_NONE` | `0` | Unused | Unused |
| `P4_EVT_NOTE_ON` | `1` | MIDI note `0..127` | Normalized velocity `0.0..1.0` |
| `P4_EVT_NOTE_OFF` | `2` | MIDI note `0..127` | Release velocity `0.0..1.0` |
| `P4_EVT_POLY_AFTERTOUCH` | `3` | MIDI note `0..127` | Pressure `0.0..1.0` |
| `P4_EVT_CC` | `4` | MIDI CC `0..127` | Normalized CC `0.0..1.0` |
| `P4_EVT_PROGRAM_CHANGE` | `5` | Program `0..127` | `1.0` |
| `P4_EVT_CHANNEL_PRESSURE` | `6` | `0` | Pressure `0.0..1.0` |
| `P4_EVT_PITCH_BEND` | `7` | `0` | Bipolar `-1.0..+1.0` |
| `P4_EVT_CTRL_VALUE` | `8` | Layer 1 `ctrl_id` | Normalized `0.0..1.0` or encoder delta |
| `P4_EVT_CLOCK` | `9` | `0` | MIDI Clock (`0xF8`) |
| `P4_EVT_START` | `10` | `0` | MIDI Start (`0xFA`) |
| `P4_EVT_STOP` | `11` | `0` | MIDI Stop (`0xFC`) |
| `P4_EVT_CONTINUE` | `12` | `0` | MIDI Continue (`0xFB`) |

## Structs

### `p4_event_t`
```c
typedef struct {
    uint8_t  type;          /* p4_event_type_t */
    uint8_t  channel;       /* MIDI channel 0..15 */
    uint16_t id;            /* Note, CC, or Layer 1 control ID */
    float    value;         /* Normalized value, velocity, bend, or delta */
    uint32_t sample_offset; /* Optional sample-accurate offset within next block */
} p4_event_t;
```

### `p4_event_queue_t`
```c
#define P4_EVENT_QUEUE_SIZE 256 /* Power of 2 */

typedef struct {
    p4_event_t buf[P4_EVENT_QUEUE_SIZE];
    atomic_uint_fast32_t head; /* Written by producer (Core 0) */
    atomic_uint_fast32_t tail; /* Written by consumer (Core 1) */
} p4_event_queue_t;
```

## Function Reference

### `p4_event_queue_init()`
```c
static inline void p4_event_queue_init(p4_event_queue_t *q);
```
Initializes `head` and `tail` atomically to `0`.

### `p4_event_queue_push()`
```c
static inline bool p4_event_queue_push(p4_event_queue_t *q, const p4_event_t *evt);
```
Copies `*evt` into `buf[head]` and publishes `head` with `memory_order_release`. Returns `false` if full.

### `p4_event_queue_pop()`
```c
static inline bool p4_event_queue_pop(p4_event_queue_t *q, p4_event_t *out);
```
Reads `head` with `memory_order_acquire`, copies `buf[tail]` to `*out`, and advances `tail` with `memory_order_release`. Returns `false` when empty.
