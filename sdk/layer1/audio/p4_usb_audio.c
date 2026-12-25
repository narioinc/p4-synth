#include "p4synth/p4_usb_audio.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include <string.h>

typedef struct {
    int32_t          *tx_ring;   /* Interleaved stereo S24-in-int32 ring */
    int32_t          *rx_ring;
    uint32_t          mask;      /* ring_frames - 1 (power-of-two) */
    volatile uint32_t tx_w;
    volatile uint32_t tx_r;
    volatile uint32_t rx_w;
    volatile uint32_t rx_r;
    p4_uac_config_t   cfg;
    p4_uac_stats_t    stats;
    bool              inited;
} uac_state_t;

static uac_state_t s_uac;

static uint32_t next_pow2(uint32_t v)
{
    if (v < 256U) return 256U;
    v--;
    v |= v >> 1; v |= v >> 2; v |= v >> 4; v |= v >> 8; v |= v >> 16;
    return v + 1U;
}

static inline int32_t float_to_s24(float x)
{
    if (x >  0.999999f) x =  0.999999f;
    if (x < -1.0f)      x = -1.0f;
    return (int32_t)(x * 8388607.0f);
}

esp_err_t p4_usb_audio_init(const p4_uac_config_t *cfg)
{
    p4_usb_audio_deinit();
    p4_uac_config_t c = P4_UAC_CONFIG_DEFAULT();
    if (cfg) c = *cfg;
    c.ring_frames = next_pow2(c.ring_frames);

    size_t bytes = (size_t)c.ring_frames * 2U * sizeof(int32_t);
    s_uac.tx_ring = (int32_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_uac.tx_ring) {
        s_uac.tx_ring = (int32_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (!s_uac.tx_ring) return ESP_ERR_NO_MEM;

    if (c.enable_rx) {
        s_uac.rx_ring = (int32_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (!s_uac.rx_ring) {
            s_uac.rx_ring = (int32_t *)heap_caps_calloc(1, bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        }
        if (!s_uac.rx_ring) {
            p4_usb_audio_deinit();
            return ESP_ERR_NO_MEM;
        }
    }

    s_uac.cfg    = c;
    s_uac.mask   = c.ring_frames - 1U;
    s_uac.inited = true;
    return ESP_OK;
}

void p4_usb_audio_deinit(void)
{
    if (s_uac.tx_ring) heap_caps_free(s_uac.tx_ring);
    if (s_uac.rx_ring) heap_caps_free(s_uac.rx_ring);
    memset(&s_uac, 0, sizeof(s_uac));
}

uint32_t IRAM_ATTR p4_usb_audio_push_tx(const float *left, const float *right, uint32_t frames)
{
    if (!s_uac.inited || !s_uac.tx_ring || !left || !right) return 0;

    uint32_t w = s_uac.tx_w;
    uint32_t r = s_uac.tx_r;
    uint32_t cap = s_uac.mask + 1U;
    uint32_t free_frames = cap - (w - r);
    uint32_t to_write = (frames <= free_frames) ? frames : free_frames;

    if (to_write < frames) {
        s_uac.stats.tx_overruns += (frames - to_write);
    }

    for (uint32_t i = 0; i < to_write; i++) {
        uint32_t slot = ((w + i) & s_uac.mask) << 1;
        s_uac.tx_ring[slot]     = float_to_s24(left[i]);
        s_uac.tx_ring[slot + 1] = float_to_s24(right[i]);
    }
    s_uac.tx_w = w + to_write;
    s_uac.stats.tx_frames_pushed += to_write;
    return to_write;
}

size_t p4_usb_audio_pull_tx_bytes(uint8_t *dst_bytes, size_t max_bytes)
{
    if (!s_uac.inited || !s_uac.tx_ring || !dst_bytes || max_bytes == 0) return 0;

    const size_t bpf = (s_uac.cfg.format == P4_UAC_FMT_S24_3LE) ? 6U : 4U;
    uint32_t req_frames = (uint32_t)(max_bytes / bpf);
    uint32_t r = s_uac.tx_r;
    uint32_t avail = s_uac.tx_w - r;
    uint32_t n = (req_frames <= avail) ? req_frames : avail;

    uint8_t *p = dst_bytes;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t slot = ((r + i) & s_uac.mask) << 1;
        int32_t l = s_uac.tx_ring[slot];
        int32_t rv = s_uac.tx_ring[slot + 1];
        if (s_uac.cfg.format == P4_UAC_FMT_S24_3LE) {
            p[0] = (uint8_t)(l & 0xFF);        p[1] = (uint8_t)((l >> 8) & 0xFF);  p[2] = (uint8_t)((l >> 16) & 0xFF);
            p[3] = (uint8_t)(rv & 0xFF);       p[4] = (uint8_t)((rv >> 8) & 0xFF); p[5] = (uint8_t)((rv >> 16) & 0xFF);
            p += 6;
        } else {
            int16_t l16 = (int16_t)(l >> 8);
            int16_t r16 = (int16_t)(rv >> 8);
            p[0] = (uint8_t)(l16 & 0xFF);      p[1] = (uint8_t)((l16 >> 8) & 0xFF);
            p[2] = (uint8_t)(r16 & 0xFF);      p[3] = (uint8_t)((r16 >> 8) & 0xFF);
            p += 4;
        }
    }
    s_uac.tx_r = r + n;
    s_uac.stats.tx_frames_sent += n;

    if (n < req_frames) {
        memset(p, 0, (size_t)(req_frames - n) * bpf);
    }
    return (size_t)req_frames * bpf;
}

size_t p4_usb_audio_push_rx_bytes(const uint8_t *src_bytes, size_t len_bytes)
{
    if (!s_uac.inited || !s_uac.rx_ring || !src_bytes || len_bytes == 0) return 0;

    const size_t bpf = (s_uac.cfg.format == P4_UAC_FMT_S24_3LE) ? 6U : 4U;
    uint32_t in_frames = (uint32_t)(len_bytes / bpf);
    uint32_t w = s_uac.rx_w;
    uint32_t cap = s_uac.mask + 1U;
    uint32_t free_f = cap - (w - s_uac.rx_r);
    uint32_t n = (in_frames <= free_f) ? in_frames : free_f;

    const uint8_t *p = src_bytes;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t slot = ((w + i) & s_uac.mask) << 1;
        if (s_uac.cfg.format == P4_UAC_FMT_S24_3LE) {
            int32_t l  = ((int32_t)(int8_t)p[2] << 16) | ((int32_t)p[1] << 8) | p[0];
            int32_t rv = ((int32_t)(int8_t)p[5] << 16) | ((int32_t)p[4] << 8) | p[3];
            s_uac.rx_ring[slot]     = l;
            s_uac.rx_ring[slot + 1] = rv;
            p += 6;
        } else {
            int16_t l16 = (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
            int16_t r16 = (int16_t)((uint16_t)p[2] | ((uint16_t)p[3] << 8));
            s_uac.rx_ring[slot]     = (int32_t)l16 << 8;
            s_uac.rx_ring[slot + 1] = (int32_t)r16 << 8;
            p += 4;
        }
    }
    s_uac.rx_w = w + n;
    s_uac.stats.rx_frames_received += n;
    return (size_t)n * bpf;
}

uint32_t IRAM_ATTR p4_usb_audio_pop_rx(float *left, float *right, uint32_t frames)
{
    if (!left || !right) return 0;
    if (!s_uac.inited || !s_uac.rx_ring) {
        memset(left, 0, frames * sizeof(float));
        memset(right, 0, frames * sizeof(float));
        return 0;
    }

    uint32_t r = s_uac.rx_r;
    uint32_t avail = s_uac.rx_w - r;
    uint32_t n = (frames <= avail) ? frames : avail;
    const float inv_s24 = 1.0f / 8388608.0f;

    for (uint32_t i = 0; i < n; i++) {
        uint32_t slot = ((r + i) & s_uac.mask) << 1;
        left[i]  = (float)s_uac.rx_ring[slot]     * inv_s24;
        right[i] = (float)s_uac.rx_ring[slot + 1] * inv_s24;
    }
    s_uac.rx_r = r + n;
    if (n < frames) {
        memset(left + n, 0, (frames - n) * sizeof(float));
        memset(right + n, 0, (frames - n) * sizeof(float));
        s_uac.stats.rx_underruns += (frames - n);
    }
    return n;
}

void p4_usb_audio_set_streaming(bool active)
{
    s_uac.stats.host_streaming = active;
}

void p4_usb_audio_get_stats(p4_uac_stats_t *out)
{
    if (!out) return;
    *out = s_uac.stats;
}
