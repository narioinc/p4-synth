#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdatomic.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_ringbuf.h
 * @brief Lock-free Single-Producer Single-Consumer (SPSC) Core 0 -> Core 1 event ring buffer.
 *
 * Uses C11 acquire/release atomics so Core 0 (MIDI, touch, controls, WebUI) can
 * enqueue normalized events without ever blocking or taking mutexes on Core 1.
 */

/**
 * @brief Normalized MIDI / Control event passed lock-free from Core 0 -> Core 1.
 */
typedef enum {
    P4_EVT_NONE = 0,
    P4_EVT_NOTE_ON,
    P4_EVT_NOTE_OFF,
    P4_EVT_POLY_AFTERTOUCH,
    P4_EVT_CC,
    P4_EVT_PROGRAM_CHANGE,
    P4_EVT_CHANNEL_PRESSURE,
    P4_EVT_PITCH_BEND,
    P4_EVT_CTRL_VALUE,      /*!< Unified Layer 1 control value update (fader/pot/encoder/pad/btn) */
    P4_EVT_CLOCK,
    P4_EVT_START,
    P4_EVT_STOP,
    P4_EVT_CONTINUE,
} p4_event_type_t;

typedef struct {
    uint8_t type;           /*!< p4_event_type_t */
    uint8_t channel;        /*!< MIDI channel 0..15 */
    uint16_t id;            /*!< Note number, CC number, or Layer 1 control ID */
    float value;            /*!< Normalized 0..1, velocity 0..1, pitch bend -1..+1, or raw value */
    uint32_t sample_offset; /*!< Optional sample offset within the next audio block */
} p4_event_t;

#define P4_EVENT_QUEUE_SIZE 256 /* Must be power of 2 */

typedef struct {
    p4_event_t buf[P4_EVENT_QUEUE_SIZE];
    atomic_uint_fast32_t head; /* Written only by producer (Core 0) */
    atomic_uint_fast32_t tail; /* Written only by consumer (Core 1) */
} p4_event_queue_t;

/** @brief Reset ring buffer head and tail indices to empty. */
static inline void p4_event_queue_init(p4_event_queue_t *q)
{
    atomic_init(&q->head, 0);
    atomic_init(&q->tail, 0);
}

/** @brief Enqueue one event from Core 0 producer; returns false if queue is full. */
static inline bool p4_event_queue_push(p4_event_queue_t *q, const p4_event_t *evt)
{
    uint32_t head = atomic_load_explicit(&q->head, memory_order_relaxed);
    uint32_t next = (head + 1U) & (P4_EVENT_QUEUE_SIZE - 1U);
    if (next == atomic_load_explicit(&q->tail, memory_order_acquire)) {
        return false; /* Full */
    }
    q->buf[head] = *evt;
    atomic_store_explicit(&q->head, next, memory_order_release);
    return true;
}

/** @brief Dequeue one event on Core 1 audio consumer; returns false if queue is empty. */
static inline bool p4_event_queue_pop(p4_event_queue_t *q, p4_event_t *out)
{
    uint32_t tail = atomic_load_explicit(&q->tail, memory_order_relaxed);
    if (tail == atomic_load_explicit(&q->head, memory_order_acquire)) {
        return false; /* Empty */
    }
    *out = q->buf[tail];
    atomic_store_explicit(&q->tail, (tail + 1U) & (P4_EVENT_QUEUE_SIZE - 1U), memory_order_release);
    return true;
}

#ifdef __cplusplus
}
#endif
