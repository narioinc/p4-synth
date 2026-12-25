#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_ableton_link.h
 * @brief Wireless Ableton Link-Style Tempo, Beat & Bar-Phase Synchronization.
 *
 * Synchronizes tempo (BPM), fractional beat position, quantum (bar length, e.g.
 * 4.0 beats), and transport start/stop across Wi-Fi peers via UDP beacons routed
 * through the ESP32-C6 radio bridge. Uses a smooth phase-locked loop (PLL) so
 * local sequencer clocks converge to network peers without audible pitch/glitch jumps.
 */

#define P4_LINK_DEFAULT_PORT 20808
#define P4_LINK_MAGIC        0x50344C4BU /* "P4LK" */

typedef struct __attribute__((packed)) {
    uint32_t magic;            /*!< P4_LINK_MAGIC */
    uint32_t peer_id;          /*!< Unique 32-bit peer session ID */
    uint32_t seq;              /*!< Monotonic beacon sequence number */
    float    bpm;              /*!< Session tempo in BPM [20.0 .. 300.0] */
    float    quantum;          /*!< Beats per bar (default 4.0) */
    double   beat;             /*!< Continuous beat timeline position */
    uint64_t timestamp_us;     /*!< Sender monotonic clock timestamp in microseconds */
    uint8_t  playing;          /*!< 1 = transport running, 0 = stopped */
    uint8_t  reserved[3];
} p4_link_beacon_t;

typedef struct {
    uint32_t peer_id;
    bool     enabled;
    bool     playing;
    float    bpm;
    float    quantum;
    double   beat;
    uint64_t last_tick_us;
    uint64_t last_rx_us;
    uint32_t tx_seq;
    uint8_t  num_peers;
    double   phase_error_beats; /*!< Smoothed phase offset vs network peer */
} p4_ableton_link_t;

/**
 * @brief Initialize wireless tempo/phase sync engine.
 *
 * @param link     Instance pointer.
 * @param bpm      Initial tempo in BPM (e.g. 120.0f).
 * @param quantum  Bar length in beats (e.g. 4.0f for 4/4).
 */
void p4_link_init(p4_ableton_link_t *link, float bpm, float quantum);

/**
 * @brief Enable or disable peer sync participation.
 */
void p4_link_set_enabled(p4_ableton_link_t *link, bool enabled);

/**
 * @brief Set local tempo (broadcast to peers on next beacon).
 */
void p4_link_set_bpm(p4_ableton_link_t *link, float bpm);

/**
 * @brief Set transport playing state.
 */
void p4_link_set_playing(p4_ableton_link_t *link, bool playing);

/**
 * @brief Advance local beat timeline to now_us (using smooth PLL phase pull when synced).
 */
void p4_link_tick(p4_ableton_link_t *link, uint64_t now_us);

/**
 * @brief Return current fractional phase within the quantum bar [0.0 .. quantum).
 */
double p4_link_get_phase(const p4_ableton_link_t *link);

/**
 * @brief Serialize an outgoing UDP Link beacon packet (returns sizeof(p4_link_beacon_t)).
 */
size_t p4_link_build_beacon(p4_ableton_link_t *link, uint64_t now_us, uint8_t *out_buf, size_t max_len);

/**
 * @brief Ingest an incoming UDP Link beacon packet from the C6 Wi-Fi bridge and update PLL.
 */
esp_err_t p4_link_handle_beacon(p4_ableton_link_t *link, const uint8_t *data, size_t len, uint64_t now_us);

#ifdef __cplusplus
}
#endif
