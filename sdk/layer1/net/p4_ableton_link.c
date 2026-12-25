#include "p4synth/p4_ableton_link.h"
#include "esp_random.h"
#include <string.h>
#include <math.h>

static inline float clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

void p4_link_init(p4_ableton_link_t *link, float bpm, float quantum)
{
    if (!link) return;
    memset(link, 0, sizeof(*link));
    link->peer_id = esp_random();
    if (link->peer_id == 0) link->peer_id = 0x50340001U;
    link->bpm     = clampf(bpm, 20.0f, 300.0f);
    link->quantum = clampf(quantum, 1.0f, 16.0f);
    link->enabled = false;
    link->playing = false;
}

void p4_link_set_enabled(p4_ableton_link_t *link, bool enabled)
{
    if (!link) return;
    link->enabled = enabled;
    if (!enabled) {
        link->num_peers = 0;
        link->phase_error_beats = 0.0;
    }
}

void p4_link_set_bpm(p4_ableton_link_t *link, float bpm)
{
    if (!link) return;
    link->bpm = clampf(bpm, 20.0f, 300.0f);
}

void p4_link_set_playing(p4_ableton_link_t *link, bool playing)
{
    if (!link) return;
    link->playing = playing;
}

void p4_link_tick(p4_ableton_link_t *link, uint64_t now_us)
{
    if (!link) return;
    if (link->last_tick_us == 0 || now_us <= link->last_tick_us) {
        link->last_tick_us = now_us;
        return;
    }

    double dt_s = (double)(now_us - link->last_tick_us) * 1e-6;
    if (dt_s > 0.5) dt_s = 0.5; /* guard sleep/pause jumps */
    link->last_tick_us = now_us;

    /* Timeout remote peers if no beacon received for 4 seconds */
    if (link->num_peers > 0 && now_us > link->last_rx_us + 4000000ULL) {
        link->num_peers = 0;
        link->phase_error_beats = 0.0;
    }

    double d_beats = dt_s * ((double)link->bpm / 60.0);
    /* Smooth PLL phase nudge (pulls out phase error over ~250 ms without glitches) */
    if (link->enabled && link->num_peers > 0 && fabs(link->phase_error_beats) > 1e-5) {
        double corr = link->phase_error_beats * fmin(1.0, dt_s * 4.0);
        d_beats += corr;
        link->phase_error_beats -= corr;
    }
    link->beat += d_beats;
}

double p4_link_get_phase(const p4_ableton_link_t *link)
{
    if (!link || link->quantum <= 0.0f) return 0.0;
    double p = fmod(link->beat, (double)link->quantum);
    if (p < 0.0) p += (double)link->quantum;
    return p;
}

size_t p4_link_build_beacon(p4_ableton_link_t *link, uint64_t now_us, uint8_t *out_buf, size_t max_len)
{
    if (!link || !out_buf || max_len < sizeof(p4_link_beacon_t)) return 0;
    p4_link_tick(link, now_us);

    p4_link_beacon_t pkt;
    memset(&pkt, 0, sizeof(pkt));
    pkt.magic        = P4_LINK_MAGIC;
    pkt.peer_id      = link->peer_id;
    pkt.seq          = ++link->tx_seq;
    pkt.bpm          = link->bpm;
    pkt.quantum      = link->quantum;
    pkt.beat         = link->beat;
    pkt.timestamp_us = now_us;
    pkt.playing      = link->playing ? 1U : 0U;

    memcpy(out_buf, &pkt, sizeof(pkt));
    return sizeof(pkt);
}

esp_err_t p4_link_handle_beacon(p4_ableton_link_t *link, const uint8_t *data, size_t len, uint64_t now_us)
{
    if (!link || !data || len < sizeof(p4_link_beacon_t)) return ESP_ERR_INVALID_ARG;
    if (!link->enabled) return ESP_OK;

    p4_link_beacon_t pkt;
    memcpy(&pkt, data, sizeof(pkt));
    if (pkt.magic != P4_LINK_MAGIC) return ESP_ERR_INVALID_ARG;
    if (pkt.peer_id == link->peer_id) return ESP_OK; /* ignore own broadcast echo */

    p4_link_tick(link, now_us);
    link->last_rx_us = now_us;
    if (link->num_peers == 0) link->num_peers = 1;

    /* Adopt peer tempo cleanly */
    if (pkt.bpm >= 20.0f && pkt.bpm <= 300.0f) {
        link->bpm = 0.7f * link->bpm + 0.3f * pkt.bpm;
    }

    /* Compute wrapped phase difference within quantum bar [-Q/2 .. +Q/2] */
    double q = (double)link->quantum;
    double peer_phase = fmod(pkt.beat, q);
    if (peer_phase < 0.0) peer_phase += q;
    double my_phase = p4_link_get_phase(link);

    double err = peer_phase - my_phase;
    if (err >  0.5 * q) err -= q;
    if (err < -0.5 * q) err += q;
    link->phase_error_beats = err;

    return ESP_OK;
}
