#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_ota.h"
#include "p4synth/p4_net_midi.h"
#include "p4_link_proto.h"

#include <string.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/sdmmc_host.h"
#include "driver/gpio.h"
#include "sdmmc_cmd.h"
#include "esp_serial_slave_link/essl_sdio.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_attr.h"

static const char *TAG = "p4_sdio_link";

static essl_handle_t s_essl = NULL;
static sdmmc_card_t s_card;
static SemaphoreHandle_t s_tx_mux = NULL;
static TaskHandle_t s_sdio_task = NULL;
static volatile bool s_online = false;
static volatile bool s_send_schema = false;
static volatile uint8_t s_ws_client_count = 0;

/* Arbitrary uint16_t ctrl_id coalescing table (supports ALL IDs 0..65535, incl. P4-NOVA 300+ & FM-1!) */
#define CTRL_DIRTY_MAX 128
typedef struct {
    uint16_t ctrl_id;
    float    value;
} dirty_ctrl_entry_t;

static portMUX_TYPE s_ctrl_spin = portMUX_INITIALIZER_UNLOCKED;
static dirty_ctrl_entry_t s_dirty_ctrls[CTRL_DIRTY_MAX];
static uint16_t s_dirty_ctrl_count = 0;

#define FB_BAND_H 8
#define FB_MAX_BANDS 32
static uint32_t s_band_hash[FB_MAX_BANDS];
static bool s_band_valid[FB_MAX_BANDS];
static volatile int s_fb_cur_band = 0;
static volatile int s_fb_end_band = 0;
static int s_consec_err = 0;

static p4_sdio_key_cb_t s_key_cb = NULL;
static void *s_key_cb_ctx = NULL;

static DMA_ATTR __attribute__((aligned(64))) uint8_t s_tx_buf[P4_SDIO_BUF_SIZE];
static DMA_ATTR __attribute__((aligned(64))) uint8_t s_rx_buf[P4_SDIO_BUF_SIZE];

/* 64 KB PSRAM ring-buffered async OTA flash writer (decouples SDIO RX from SPI flash erase/write) */
#define OTA_RING_SIZE (64U * 1024U)
static uint8_t *s_ota_ring = NULL;
static atomic_uint_fast32_t s_ota_r_idx = 0;
static atomic_uint_fast32_t s_ota_w_idx = 0;
static atomic_bool s_ota_writer_err = false;
static TaskHandle_t s_ota_writer_task = NULL;

static void ota_flash_writer_task(void *arg)
{
    (void)arg;
    uint8_t tmp[4096];
    while (1) {
        uint32_t r = atomic_load_explicit(&s_ota_r_idx, memory_order_relaxed);
        uint32_t w = atomic_load_explicit(&s_ota_w_idx, memory_order_acquire);
        uint32_t avail = w - r;
        if (avail == 0) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
            continue;
        }
        uint32_t take = avail > sizeof(tmp) ? (uint32_t)sizeof(tmp) : avail;
        uint32_t pos = r & (OTA_RING_SIZE - 1U);
        uint32_t first = OTA_RING_SIZE - pos;
        if (first >= take) {
            memcpy(tmp, s_ota_ring + pos, take);
        } else {
            memcpy(tmp, s_ota_ring + pos, first);
            memcpy(tmp + first, s_ota_ring, take - first);
        }
        if (p4_ota_write(tmp, take) != ESP_OK) {
            atomic_store_explicit(&s_ota_writer_err, true, memory_order_release);
        }
        atomic_store_explicit(&s_ota_r_idx, r + take, memory_order_release);
    }
}

static bool ota_ring_push(const uint8_t *data, size_t len)
{
    if (!s_ota_ring) {
        s_ota_ring = (uint8_t *)heap_caps_malloc(OTA_RING_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_ota_ring) return (p4_ota_write(data, len) == ESP_OK);
    }
    if (!s_ota_writer_task) {
        xTaskCreatePinnedToCore(ota_flash_writer_task, "p4_ota_wr", 4096, NULL, 4, &s_ota_writer_task, 0);
    }
    /* Wait briefly for ring space if flash erase is catching up */
    for (int tries = 0; tries < 500; tries++) {
        uint32_t w = atomic_load_explicit(&s_ota_w_idx, memory_order_relaxed);
        uint32_t r = atomic_load_explicit(&s_ota_r_idx, memory_order_acquire);
        if (OTA_RING_SIZE - (w - r) >= len) {
            uint32_t pos = w & (OTA_RING_SIZE - 1U);
            uint32_t first = OTA_RING_SIZE - pos;
            if (first >= len) {
                memcpy(s_ota_ring + pos, data, len);
            } else {
                memcpy(s_ota_ring + pos, data, first);
                memcpy(s_ota_ring, data + first, len - first);
            }
            atomic_store_explicit(&s_ota_w_idx, w + (uint32_t)len, memory_order_release);
            xTaskNotifyGive(s_ota_writer_task);
            return !atomic_load_explicit(&s_ota_writer_err, memory_order_acquire);
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return false;
}

static bool ota_ring_drain(void)
{
    for (int tries = 0; tries < 2000; tries++) {
        uint32_t w = atomic_load_explicit(&s_ota_w_idx, memory_order_acquire);
        uint32_t r = atomic_load_explicit(&s_ota_r_idx, memory_order_acquire);
        if (w == r) break;
        if (s_ota_writer_task) xTaskNotifyGive(s_ota_writer_task);
        vTaskDelay(pdMS_TO_TICKS(2));
    }
    return !atomic_load_explicit(&s_ota_writer_err, memory_order_acquire);
}

static inline uint32_t hash_band(const uint16_t *px, size_t count)
{
    uint32_t h = 2166136261u;
    const uint32_t *p32 = (const uint32_t *)px;
    size_t n32 = count >> 1;
    for (size_t i = 0; i < n32; i++) {
        h ^= p32[i];
        h *= 16777619u;
    }
    return h;
}

static bool sdio_send_packet_flags(p4_link_msg_type_t type, uint8_t flags, const void *payload, uint16_t len)
{
    if (!s_online || !s_essl || sizeof(p4_link_hdr_t) + len > P4_SDIO_BUF_SIZE) {
        return false;
    }
    if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(25)) != pdTRUE) {
        return false;
    }

    p4_link_hdr_t *hdr = (p4_link_hdr_t *)s_tx_buf;
    hdr->magic0 = P4_LINK_MAGIC0;
    hdr->magic1 = P4_LINK_MAGIC1;
    hdr->type   = (uint8_t)type;
    hdr->flags  = flags;
    hdr->len    = len;
    if (payload && len > 0) {
        memcpy(s_tx_buf + sizeof(p4_link_hdr_t), payload, len);
    }

    size_t total = sizeof(p4_link_hdr_t) + len;
    esp_err_t err = essl_send_packet(s_essl, s_tx_buf, total, 100);
    if (err == ESP_OK) {
        s_consec_err = 0;
    } else if (++s_consec_err >= 8) {
        s_consec_err = 0;
        s_online = false;
        s_ws_client_count = 0;
    }
    xSemaphoreGive(s_tx_mux);
    return (err == ESP_OK);
}

static bool sdio_send_packet(p4_link_msg_type_t type, const void *payload, uint16_t len)
{
    return sdio_send_packet_flags(type, 0, payload, len);
}

/* Non-blocking Virtual Display Sink (only registered when NO physical display is active).
 * Marks dirty 8-row bands in the double-buffered TX snapshot and wakes sdio_link_task immediately! */
static void virtual_display_flush_cb(void *ctx, int x, int y, int w, int h, const uint16_t *fb)
{
    (void)ctx; (void)x; (void)w; (void)fb;
    if (h <= 0 || p4_display_is_physical_active() || s_ws_client_count == 0) return;
    int b0 = (y < 0 ? 0 : y) / FB_BAND_H;
    int b1 = (y + h + FB_BAND_H - 1) / FB_BAND_H;
    int max_b = (p4_display_height() + FB_BAND_H - 1) / FB_BAND_H;
    if (b1 > max_b) b1 = max_b;
    if (b1 > FB_MAX_BANDS) b1 = FB_MAX_BANDS;
    if (s_fb_cur_band >= s_fb_end_band) {
        s_fb_cur_band = b0;
        s_fb_end_band = b1;
    } else {
        if (b0 < s_fb_cur_band) s_fb_cur_band = b0;
        if (b1 > s_fb_end_band) s_fb_end_band = b1;
    }
    if (s_sdio_task) {
        xTaskNotifyGive(s_sdio_task);
    }
}

/* PackBits Hybrid RLE (encoding = 2) for RGB565 scanlines (supports arbitrary sub-rect width!) */
static size_t rle_encode_rect(const uint16_t *fb, int fb_w, int x0, int y0, int w, int rows, uint8_t *out, size_t cap)
{
    size_t o = 0;
    size_t total = (size_t)w * (size_t)rows;
    size_t i = 0;
    bool full_row = (x0 == 0 && w == fb_w);
    const uint16_t *base = fb + (size_t)y0 * (size_t)fb_w;

    #define PX_AT(idx) (full_row ? base[(idx)] : fb[(size_t)(y0 + (int)((idx) / (size_t)w)) * (size_t)fb_w + (size_t)(x0 + (int)((idx) % (size_t)w))])

    while (i < total) {
        uint16_t val = PX_AT(i);
        size_t run = 1;
        while (i + run < total && run < 129u && PX_AT(i + run) == val) {
            run++;
        }
        if (run >= 2u) {
            if (o + 3u > cap) return 0;
            out[o++] = (uint8_t)(0x80u | (run - 2u));
            out[o++] = (uint8_t)(val & 0xFFu);
            out[o++] = (uint8_t)(val >> 8);
            i += run;
            continue;
        }

        size_t lit_start = i;
        size_t lit_len = 1;
        i++;
        while (i < total && lit_len < 128u) {
            if (i + 2 < total && PX_AT(i) == PX_AT(i + 1) && PX_AT(i) == PX_AT(i + 2)) {
                break;
            }
            i++;
            lit_len++;
        }
        if (o + 1u + lit_len * 2u > cap) return 0;
        out[o++] = (uint8_t)(lit_len - 1u);
        if (full_row) {
            memcpy(out + o, &base[lit_start], lit_len * sizeof(uint16_t));
            o += lit_len * 2u;
        } else {
            for (size_t k = 0; k < lit_len; k++) {
                uint16_t pv = PX_AT(lit_start + k);
                out[o++] = (uint8_t)(pv & 0xFFu);
                out[o++] = (uint8_t)(pv >> 8);
            }
        }
    }
    #undef PX_AT
    return o;
}

/* Zero-copy single-hash PackBits RLE streamer with P4_FB_FLAG_FRAME_END for atomic browser paints */
static void stream_fb_stripes(int max_pkts)
{
    if (!s_online || s_ws_client_count == 0 || p4_display_is_physical_active()) {
        s_fb_cur_band = s_fb_end_band;
        return;
    }
    if (s_fb_cur_band >= s_fb_end_band) return;

    /* Read from the frozen double-buffered TX snapshot — zero tearing & zero half-drawn hashes! */
    const uint16_t *fb = p4_display_tx_fb();
    if (!fb) return;

    const int fb_w = (int)p4_display_width();
    const int fb_h = (int)p4_display_height();
    const size_t max_payload = P4_SDIO_BUF_SIZE - sizeof(p4_link_hdr_t) - sizeof(p4_link_fb_rect_hdr_t);

    /* Pre-compute hashes ONCE for remaining bands in this frame (eliminates double PSRAM reads!) */
    uint32_t cur_hashes[FB_MAX_BANDS];
    bool band_changed[FB_MAX_BANDS];
    int last_changed_band = -1;
    for (int b = s_fb_cur_band; b < s_fb_end_band; b++) {
        int y0 = b * FB_BAND_H;
        int bh = (y0 + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - y0);
        if (bh <= 0) {
            band_changed[b] = false;
            continue;
        }
        uint32_t h = hash_band(fb + (size_t)y0 * (size_t)fb_w, (size_t)fb_w * (size_t)bh);
        cur_hashes[b] = h;
        band_changed[b] = !(s_band_valid[b] && s_band_hash[b] == h);
        if (band_changed[b]) last_changed_band = b;
    }
    if (last_changed_band < 0) {
        s_fb_cur_band = s_fb_end_band;
        return;
    }

    int sent = 0;
    while (sent < max_pkts && s_fb_cur_band <= last_changed_band && s_online) {
        int b = s_fb_cur_band;
        if (!band_changed[b]) {
            s_fb_cur_band++;
            continue;
        }
        int y0 = b * FB_BAND_H;
        int bh = (y0 + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - y0);

        if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(25)) != pdTRUE) break;

        uint8_t *pkt_payload = s_tx_buf + sizeof(p4_link_hdr_t);
        uint8_t *rle_dst = pkt_payload + sizeof(p4_link_fb_rect_hdr_t);

        /* Pack up to 24 consecutive changed bands directly into s_tx_buf (zero extra memcpy!) */
        int rows = bh;
        size_t rle_len = rle_encode_rect(fb, fb_w, 0, y0, fb_w, rows, rle_dst, max_payload);
        int bands_packed = 1;

        if (rle_len > 0) {
            while (b + bands_packed <= last_changed_band && bands_packed < 24) {
                int nb = b + bands_packed;
                if (!band_changed[nb]) break;
                int ny = nb * FB_BAND_H;
                int nbh = (ny + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - ny);
                size_t add = rle_encode_rect(fb, fb_w, 0, ny, fb_w, nbh,
                                             rle_dst + rle_len, max_payload - rle_len);
                if (add == 0) break;
                rle_len += add;
                rows += nbh;
                bands_packed++;
            }

            bool is_last = (b + bands_packed > last_changed_band);
            p4_link_fb_rect_hdr_t *rh = (p4_link_fb_rect_hdr_t *)pkt_payload;
            rh->x = 0; rh->y = (uint16_t)y0; rh->w = (uint16_t)fb_w; rh->h = (uint16_t)rows;
            rh->encoding = 2; /* PackBits Hybrid RLE RGB565 */
            rh->reserved = is_last ? P4_FB_FLAG_FRAME_END : 0;

            uint16_t payload_len = (uint16_t)(sizeof(p4_link_fb_rect_hdr_t) + rle_len);
            p4_link_hdr_t *hdr = (p4_link_hdr_t *)s_tx_buf;
            hdr->magic0 = P4_LINK_MAGIC0;
            hdr->magic1 = P4_LINK_MAGIC1;
            hdr->type   = (uint8_t)P4_LINK_MSG_FB_RECT;
            hdr->flags  = 0;
            hdr->len    = payload_len;

            esp_err_t err = essl_send_packet(s_essl, s_tx_buf, sizeof(p4_link_hdr_t) + payload_len, 100);
            xSemaphoreGive(s_tx_mux);

            if (err == ESP_OK) {
                s_consec_err = 0;
                for (int k = 0; k < bands_packed; k++) {
                    s_band_hash[b + k] = cur_hashes[b + k];
                    s_band_valid[b + k] = true;
                }
                s_fb_cur_band += bands_packed;
                sent++;
            } else {
                if (++s_consec_err >= 8) {
                    s_consec_err = 0;
                    s_online = false;
                    s_ws_client_count = 0;
                }
                break;
            }
        } else {
            xSemaphoreGive(s_tx_mux);
            /* Fallback to RAW 4-row stripes if a band is uncompressible */
            int half = bh > 4 ? 4 : bh;
            bool ok = true;
            for (int sub = 0; sub < bh && ok; sub += half) {
                int sh = (sub + half <= bh) ? half : (bh - sub);
                bool is_last = (b == last_changed_band && sub + sh >= bh);
                if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(25)) != pdTRUE) { ok = false; break; }
                uint8_t *p = s_tx_buf + sizeof(p4_link_hdr_t);
                p4_link_fb_rect_hdr_t *rh = (p4_link_fb_rect_hdr_t *)p;
                rh->x = 0; rh->y = (uint16_t)(y0 + sub); rh->w = (uint16_t)fb_w; rh->h = (uint16_t)sh;
                rh->encoding = 0;
                rh->reserved = is_last ? P4_FB_FLAG_FRAME_END : 0;
                size_t px_bytes = (size_t)fb_w * (size_t)sh * sizeof(uint16_t);
                memcpy(p + sizeof(p4_link_fb_rect_hdr_t),
                       fb + (size_t)(y0 + sub) * (size_t)fb_w, px_bytes);
                uint16_t plen = (uint16_t)(sizeof(p4_link_fb_rect_hdr_t) + px_bytes);
                p4_link_hdr_t *hdr = (p4_link_hdr_t *)s_tx_buf;
                hdr->magic0 = P4_LINK_MAGIC0; hdr->magic1 = P4_LINK_MAGIC1;
                hdr->type = (uint8_t)P4_LINK_MSG_FB_RECT; hdr->flags = 0; hdr->len = plen;
                ok = (essl_send_packet(s_essl, s_tx_buf, sizeof(p4_link_hdr_t) + plen, 100) == ESP_OK);
                xSemaphoreGive(s_tx_mux);
                sent++;
            }
            if (ok) {
                s_band_hash[b] = cur_hashes[b];
                s_band_valid[b] = true;
                s_fb_cur_band++;
            } else {
                break;
            }
        }
    }
    if (s_fb_cur_band > last_changed_band) {
        s_fb_cur_band = s_fb_end_band;
    }
}

/* Flush all dirty controls (ANY 16-bit ctrl_id!) as ONE batched binary P4_LINK_MSG_CTRL_BATCH packet */
static void flush_dirty_controls_batch(void)
{
    if (!s_online || s_ws_client_count == 0) return;

    static dirty_ctrl_entry_t snap[CTRL_DIRTY_MAX];
    uint16_t count = 0;

    portENTER_CRITICAL(&s_ctrl_spin);
    count = s_dirty_ctrl_count;
    if (count > 0) {
        memcpy(snap, s_dirty_ctrls, count * sizeof(dirty_ctrl_entry_t));
        s_dirty_ctrl_count = 0;
    }
    portEXIT_CRITICAL(&s_ctrl_spin);

    if (count == 0) return;

    static uint8_t batch_buf[sizeof(p4_link_ctrl_batch_hdr_t) + CTRL_DIRTY_MAX * sizeof(p4_link_ctrl_item_t)];
    p4_link_ctrl_batch_hdr_t *bh = (p4_link_ctrl_batch_hdr_t *)batch_buf;
    bh->count = count;
    bh->reserved = 0;
    p4_link_ctrl_item_t *items = (p4_link_ctrl_item_t *)(batch_buf + sizeof(*bh));
    for (uint16_t i = 0; i < count; i++) {
        items[i].ctrl_id = snap[i].ctrl_id;
        items[i].value   = snap[i].value;
    }
    uint16_t total_len = (uint16_t)(sizeof(*bh) + count * sizeof(p4_link_ctrl_item_t));
    sdio_send_packet(P4_LINK_MSG_CTRL_BATCH, batch_buf, total_len);
}

static esp_err_t init_sdio_host_once(void)
{
    static bool host_ready = false;
    static int s_sdio_khz = 40000;
    if (!host_ready) {
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.slot = SDMMC_HOST_SLOT_1;
        host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
        host.max_freq_khz = 20000; /* 20 MHz 4-bit SDIO (matches Slot 0 microSD clock!) */
        ESP_ERROR_CHECK(sdmmc_host_init());

        sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
        slot_cfg.flags = SDMMC_SLOT_FLAG_INTERNAL_PULLUP;
        slot_cfg.width = 4;
        slot_cfg.clk = P4_PIN_SDIO_CLK;
        slot_cfg.cmd = P4_PIN_SDIO_CMD;
        slot_cfg.d0  = P4_PIN_SDIO_D0;
        slot_cfg.d1  = P4_PIN_SDIO_D1;
        slot_cfg.d2  = P4_PIN_SDIO_D2;
        slot_cfg.d3  = P4_PIN_SDIO_D3;
        ESP_ERROR_CHECK(sdmmc_host_init_slot(host.slot, &slot_cfg));
        host_ready = true;
    }

    /* Match Slot 0 microSD 20 MHz clock to avoid shared-SDMMC divider/phase mismatch */
    static const int k_freqs[] = { 20000, 10000 };
    esp_err_t err = ESP_FAIL;
    for (size_t i = 0; i < sizeof(k_freqs) / sizeof(k_freqs[0]); i++) {
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.slot = SDMMC_HOST_SLOT_1;
        host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
        host.max_freq_khz = k_freqs[i];
        err = sdmmc_card_init(&host, &s_card);
        if (err == ESP_OK) {
            s_sdio_khz = k_freqs[i];
            break;
        }
    }
    if (err != ESP_OK) {
        return err;
    }
    ESP_LOGI(TAG, "4-bit SDIO card negotiated @ %d MHz", s_sdio_khz / 1000);

    essl_sdio_config_t essl_cfg = {
        .card = &s_card,
        .recv_buffer_size = P4_SDIO_BUF_SIZE,
    };
    err = essl_sdio_init_dev(&s_essl, &essl_cfg);
    if (err != ESP_OK) return err;

    err = essl_init(s_essl, 1000);
    if (err != ESP_OK) {
        essl_sdio_deinit_dev(s_essl);
        s_essl = NULL;
        return err;
    }
    return ESP_OK;
}

static volatile bool s_send_sd_fw = false;
static char s_sd_boot_file[48] = {0};

static void sd_fw_boot_worker(void *arg)
{
    (void)arg;
    p4_ota_sd_boot(s_sd_boot_file, NULL, NULL);
    vTaskDelete(NULL);
}

static void handle_rx_packet(const uint8_t *buf, size_t len)
{
    if (len < sizeof(p4_link_hdr_t)) return;
    const p4_link_hdr_t *hdr = (const p4_link_hdr_t *)buf;
    if (hdr->magic0 != P4_LINK_MAGIC0 || hdr->magic1 != P4_LINK_MAGIC1) return;
    if (sizeof(p4_link_hdr_t) + hdr->len > len) return;

    const uint8_t *payload = buf + sizeof(p4_link_hdr_t);
    if (hdr->type == P4_LINK_MSG_CTRL_SET && hdr->len >= sizeof(p4_link_ctrl_set_t)) {
        if (s_ws_client_count == 0) s_ws_client_count = 1;
        p4_link_ctrl_set_t cs;
        memcpy(&cs, payload, sizeof(cs));
        p4_ctrl_set_value(cs.ctrl_id, cs.value, P4_CTRL_SRC_WEBUI);
    } else if (hdr->type == P4_LINK_MSG_KEY_EVENT && hdr->len >= sizeof(p4_link_key_event_t)) {
        if (s_ws_client_count == 0) s_ws_client_count = 1;
        p4_link_key_event_t ke;
        memcpy(&ke, payload, sizeof(ke));
        if (ke.type == 3) {
            p4_controls_handle_midi_cc((uint8_t)ke.id, ke.value);
        } else {
            if (s_key_cb) {
                s_key_cb(ke.type == 1, ke.channel, (uint8_t)ke.id, ke.value, s_key_cb_ctx);
            }
            p4_event_t ev = {
                .type = (ke.type == 1) ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
                .channel = ke.channel,
                .id = ke.id,
                .value = ke.value,
            };
            p4_audio_post_event(&ev);
        }
    } else if (hdr->type == P4_LINK_MSG_NET_MIDI && hdr->len > sizeof(p4_link_net_midi_hdr_t)) {
        p4_link_net_midi_hdr_t nm;
        memcpy(&nm, payload, sizeof(nm));
        const uint8_t *raw = payload + sizeof(nm);
        size_t raw_len = hdr->len - sizeof(nm);
        if (nm.proto == P4_NET_MIDI_PROTO_OSC) {
            p4_net_midi_parse_osc(raw, raw_len);
        } else if (nm.proto == P4_NET_MIDI_PROTO_RTP) {
            p4_net_midi_parse_rtp(raw, raw_len);
        } else if (nm.proto == P4_NET_MIDI_PROTO_BLE) {
            p4_net_midi_parse_ble(raw, raw_len);
        }
    } else if (hdr->type == P4_LINK_MSG_TOUCH_EVENT && hdr->len >= sizeof(p4_link_touch_event_t)) {
        if (s_ws_client_count == 0) s_ws_client_count = 1;
        p4_link_touch_event_t te;
        memcpy(&te, payload, sizeof(te));
        p4_touch_inject_point(P4_TOUCH_SRC_WEBUI, te.pointer_id, te.x, te.y,
                              (float)te.pressure / 4095.0f, te.pressed != 0);
    } else if (hdr->type == P4_LINK_MSG_CLIENT_STATE && hdr->len >= 1) {
        uint8_t prev = s_ws_client_count;
        s_ws_client_count = payload[0];
        if (s_ws_client_count == 0) {
            s_fb_cur_band = s_fb_end_band;
        } else if (prev == 0 && !p4_display_is_physical_active()) {
            memset(s_band_valid, 0, sizeof(s_band_valid));
            p4_display_flush(true);
        }
    } else if (hdr->type == P4_LINK_MSG_SLOT_SWITCH && hdr->len >= 1) {
        uint8_t slot_idx = payload[0];
        if (slot_idx == 0xFF) {
            ESP_LOGI(TAG, "Web UI requested P4 software reset");
            p4_ota_reboot();
        } else {
            ESP_LOGI(TAG, "Web UI requested synth slot switch -> ota_%u", (unsigned)slot_idx);
            p4_ota_switch_slot(slot_idx);
        }
    } else if (hdr->type == P4_LINK_MSG_P4_OTA && hdr->len >= sizeof(p4_link_ota_hdr_t)) {
        p4_link_ota_hdr_t oh;
        memcpy(&oh, payload, sizeof(oh));
        const uint8_t *chunk = payload + sizeof(p4_link_ota_hdr_t);
        size_t chunk_len = hdr->len - sizeof(p4_link_ota_hdr_t);
        esp_err_t err = ESP_OK;
        if (oh.cmd == P4_OTA_CMD_BEGIN) {
            atomic_store_explicit(&s_ota_r_idx, 0, memory_order_release);
            atomic_store_explicit(&s_ota_w_idx, 0, memory_order_release);
            atomic_store_explicit(&s_ota_writer_err, false, memory_order_release);
            err = p4_ota_begin(oh.slot, oh.total_size);
        } else if (oh.cmd == P4_OTA_CMD_DATA) {
            err = ota_ring_push(chunk, chunk_len) ? ESP_OK : ESP_FAIL;
        } else if (oh.cmd == P4_OTA_CMD_END_BOOT || oh.cmd == P4_OTA_CMD_END_NO_BOOT) {
            p4_link_ota_ack_t ack = { .seq = oh.seq, .status = 0 };
            bool ok_drain = ota_ring_drain();
            err = ok_drain ? p4_ota_end(false) : ESP_FAIL;
            ack.status = (err == ESP_OK) ? 0 : -1;
            sdio_send_packet(P4_LINK_MSG_P4_OTA_ACK, &ack, sizeof(ack));
            if (err == ESP_OK) {
                static char sl_buf[512];
                size_t sl_len = p4_ota_serialize_slots_json(sl_buf, sizeof(sl_buf));
                if (sl_len > 0) sdio_send_packet(P4_LINK_MSG_SLOT_LIST, sl_buf, (uint16_t)sl_len);
                if (oh.cmd == P4_OTA_CMD_END_BOOT) {
                    p4_ota_switch_slot(oh.slot);
                }
            }
            return;
        } else if (oh.cmd == P4_OTA_CMD_ABORT) {
            ota_ring_drain();
            p4_ota_abort();
        }
        p4_link_ota_ack_t ack = { .seq = oh.seq, .status = (err == ESP_OK) ? 0 : -1 };
        sdio_send_packet(P4_LINK_MSG_P4_OTA_ACK, &ack, sizeof(ack));
    } else if (hdr->type == P4_LINK_MSG_SD_FW_REQ) {
        s_send_sd_fw = true;
    } else if (hdr->type == P4_LINK_MSG_SD_FW_BOOT && hdr->len > 0 && hdr->len < sizeof(s_sd_boot_file)) {
        memcpy(s_sd_boot_file, payload, hdr->len);
        s_sd_boot_file[hdr->len] = '\0';
        ESP_LOGI(TAG, "Web UI requested SD firmware boot -> %s", s_sd_boot_file);
        xTaskCreatePinnedToCore(sd_fw_boot_worker, "p4_sd_boot", 6144, NULL, 5, NULL, 0);
    } else if (hdr->type == P4_LINK_MSG_SD_FW_DEL && hdr->len > 0 && hdr->len < 48) {
        char del_name[48] = {0};
        memcpy(del_name, payload, hdr->len);
        del_name[hdr->len] = '\0';
        ESP_LOGI(TAG, "Web UI requested SD firmware delete -> %s", del_name);
        if (xSemaphoreTake(s_tx_mux, portMAX_DELAY) == pdTRUE) {
            p4_ota_sd_delete(del_name);
            xSemaphoreGive(s_tx_mux);
        }
        s_send_sd_fw = true;
    } else if (hdr->type == P4_LINK_MSG_SD_FW_UPLOAD && hdr->len >= sizeof(p4_link_ota_hdr_t)) {
        p4_link_ota_hdr_t oh;
        memcpy(&oh, payload, sizeof(oh));
        const uint8_t *chunk = payload + sizeof(p4_link_ota_hdr_t);
        size_t chunk_len = hdr->len - sizeof(p4_link_ota_hdr_t);
        esp_err_t err = ESP_OK;
        if (oh.cmd == P4_OTA_CMD_BEGIN) {
            char fname[48] = {0};
            size_t flen = chunk_len < sizeof(fname) - 1 ? chunk_len : sizeof(fname) - 1;
            memcpy(fname, chunk, flen);
            fname[flen] = '\0';
            err = p4_ota_sd_upload_begin(fname, oh.total_size);
        } else if (oh.cmd == P4_OTA_CMD_DATA) {
            err = p4_ota_sd_upload_write(chunk, chunk_len);
        } else if (oh.cmd == P4_OTA_CMD_END_NO_BOOT || oh.cmd == P4_OTA_CMD_END_BOOT) {
            /* Hold s_tx_mux during Slot 0 SD write so no other task touches shared SDMMC Slot 1 */
            if (xSemaphoreTake(s_tx_mux, portMAX_DELAY) == pdTRUE) {
                err = p4_ota_sd_upload_end();
                xSemaphoreGive(s_tx_mux);
            } else {
                err = ESP_ERR_TIMEOUT;
            }
            if (err == ESP_OK) s_send_sd_fw = true;
        } else if (oh.cmd == P4_OTA_CMD_ABORT) {
            p4_ota_sd_upload_abort();
        }
        p4_link_ota_ack_t ack = { .seq = oh.seq, .status = (err == ESP_OK) ? 0 : -1 };
        sdio_send_packet(P4_LINK_MSG_P4_OTA_ACK, &ack, sizeof(ack));
    } else if (hdr->type == P4_LINK_MSG_PING) {
        if (s_ws_client_count == 0) s_ws_client_count = 1;
        s_send_schema = true;
        if (!p4_display_is_physical_active() && p4_display_get_mode() != P4_DISPLAY_MODE_PHYSICAL) {
            memset(s_band_valid, 0, sizeof(s_band_valid));
            p4_display_flush(true);
        }
    } else if (hdr->type == P4_LINK_MSG_LOG && hdr->len > 0) {
        char logbuf[160];
        size_t n = hdr->len < sizeof(logbuf) - 1 ? hdr->len : sizeof(logbuf) - 1;
        memcpy(logbuf, payload, n);
        logbuf[n] = '\0';
        ESP_LOGI(TAG, "[C6] %s", logbuf);
    }
}

static void reset_c6_coprocessor(void)
{
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << P4_PIN_C6_RESET),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(P4_PIN_C6_RESET, 0);
    vTaskDelay(pdMS_TO_TICKS(50));
    gpio_set_level(P4_PIN_C6_RESET, 1);
    vTaskDelay(pdMS_TO_TICKS(300));
    ESP_LOGI(TAG, "ESP32-C6 reset pulse sent on GPIO%d", P4_PIN_C6_RESET);
}

static void sdio_link_task(void *arg)
{
    (void)arg;
    TickType_t last_telem = 0;
    TickType_t last_ctrl_flush = 0;
    TickType_t last_fallback_fb = 0;

    reset_c6_coprocessor();

    while (1) {
        if (!s_online) {
            if (s_essl) {
                essl_sdio_deinit_dev(s_essl);
                s_essl = NULL;
                reset_c6_coprocessor();
            }
            if (init_sdio_host_once() == ESP_OK) {
                s_online = true;
                s_consec_err = 0;
                s_send_schema = true;
                ESP_LOGI(TAG, "4-bit SDIO link to ESP32-C6 ONLINE (GPIO14-19 @ 10 MHz, disp=%s)",
                         p4_display_is_physical_active() ? "PHYSICAL" : "VIRTUAL");
            } else {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        /* 1. Drain ALL pending incoming C6 Web UI packets FIRST (non-blocking, <5 ms latency!) */
        bool got_rx = false;
        for (int rx_i = 0; rx_i < 16; rx_i++) {
            size_t rx_len = 0;
            esp_err_t rerr = ESP_ERR_TIMEOUT;
            if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                rerr = essl_get_packet(s_essl, s_rx_buf, sizeof(s_rx_buf), &rx_len, 0);
                xSemaphoreGive(s_tx_mux);
            }
            if (rerr == ESP_OK && rx_len > 0) {
                got_rx = true;
                s_consec_err = 0;
                handle_rx_packet(s_rx_buf, rx_len);
            } else if (rerr == ESP_ERR_NOT_FOUND || rerr == ESP_ERR_TIMEOUT) {
                break;
            } else {
                ESP_LOGW(TAG, "SDIO link lost (%s) — resetting C6 & reconnecting...", esp_err_to_name(rerr));
                s_online = false;
                break;
            }
        }
        if (!s_online) {
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        /* 2. Send authoritative live schema + LEDs + mandatory OTA slot list when requested */
        if (s_send_schema) {
            s_send_schema = false;
            static EXT_RAM_BSS_ATTR char schema_buf[P4_SDIO_BUF_SIZE - sizeof(p4_link_hdr_t)];
            size_t slen = p4_controls_serialize_schema(schema_buf, sizeof(schema_buf));
            if (slen > 0) {
                sdio_send_packet(P4_LINK_MSG_SCHEMA, schema_buf, (uint16_t)slen);
            }
            static char led_buf[512];
            size_t llen = p4_controls_serialize_leds(led_buf, sizeof(led_buf));
            if (llen > 0) {
                sdio_send_packet(P4_LINK_MSG_LED_STATE, led_buf, (uint16_t)llen);
            }
            static char slot_buf[512];
            size_t slot_len = p4_ota_serialize_slots_json(slot_buf, sizeof(slot_buf));
            if (slot_len > 0) {
                sdio_send_packet(P4_LINK_MSG_SLOT_LIST, slot_buf, (uint16_t)slot_len);
            }
            s_send_sd_fw = true;
        }

        if (s_send_sd_fw) {
            s_send_sd_fw = false;
            static EXT_RAM_BSS_ATTR char sd_buf[10240];
            size_t sd_len = 0;
            if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(500)) == pdTRUE) {
                sd_len = p4_ota_sd_serialize_json(sd_buf, sizeof(sd_buf));
                xSemaphoreGive(s_tx_mux);
            }
            if (sd_len > 0) {
                const size_t max_chunk = 3584;
                size_t off = 0;
                while (off < sd_len) {
                    size_t chunk = sd_len - off;
                    if (chunk > max_chunk) chunk = max_chunk;
                    uint8_t flags = 0;
                    if (off > 0) flags |= P4_LINK_FLAG_CHUNK_CONT;
                    if (off + chunk < sd_len) flags |= P4_LINK_FLAG_CHUNK_MORE;
                    if (!sdio_send_packet_flags(P4_LINK_MSG_SD_FW_LIST, flags, sd_buf + off, (uint16_t)chunk)) {
                        break;
                    }
                    off += chunk;
                }
            }
        }

        /* While wireless P4 OTA or SD upload is streaming, skip display/telemetry traffic to maximize speed */
        if (p4_ota_is_active() || p4_ota_sd_upload_is_active()) {
            if (got_rx) {
                taskYIELD();
            } else {
                vTaskDelay(pdMS_TO_TICKS(1));
            }
            continue;
        }

        TickType_t now = xTaskGetTickCount();

        /* 3. High-priority batched control & LED sync @ up to 50 Hz (every 20 ms) — NEVER blocked by display! */
        if ((now - last_ctrl_flush) >= pdMS_TO_TICKS(20)) {
            last_ctrl_flush = now;
            flush_dirty_controls_batch();
            if (s_ws_client_count > 0 && p4_controls_leds_dirty()) {
                static char led_buf[512];
                size_t llen = p4_controls_serialize_leds(led_buf, sizeof(led_buf));
                if (llen > 0) sdio_send_packet(P4_LINK_MSG_LED_STATE, led_buf, (uint16_t)llen);
            }
        }

        /* 4. Display harvest:
         *    - Physical + legacy 240x240 FM-1: flush any trailing dirty rects @ 30 Hz to 7" DSI
         *    - Virtual display: ONLY when no physical display is active & browser connected */
        if (p4_display_is_physical_active()) {
            if (p4_display_width() <= 240 && (now - last_fallback_fb) >= pdMS_TO_TICKS(33)) {
                last_fallback_fb = now;
                p4_display_flush(false);
            }
        } else if (p4_display_get_mode() != P4_DISPLAY_MODE_PHYSICAL) {
            /* Fallback harvest @ 30 Hz for apps/Layer 2 that don't call p4_display_present() explicitly */
            if (s_ws_client_count > 0 && s_fb_cur_band >= s_fb_end_band &&
                (now - last_fallback_fb) >= pdMS_TO_TICKS(33)) {
                last_fallback_fb = now;
                p4_display_flush(false);
            }
            stream_fb_stripes(8);
        }

        /* 5. Send DSP/MIDI/DisplayMode telemetry @ 10 Hz (100 ms) */
        if ((now - last_telem) >= pdMS_TO_TICKS(100)) {
            last_telem = now;
            p4_audio_stats_t ast;
            p4_usb_midi_status_t mst;
            p4_audio_get_stats(&ast);
            p4_usb_midi_get_status(&mst);

            p4_link_telemetry_t t = {0};
            t.cpu_load_pct = ast.cpu_load_pct;
            t.cpu_peak_pct = ast.cpu_peak_pct;
            t.peak_l = ast.peak_l;
            t.peak_r = ast.peak_r;
            t.xruns = ast.xruns;
            t.sample_rate = ast.sample_rate;
            t.block_frames = ast.block_frames;
            t.fb_width = p4_display_width();
            t.fb_height = p4_display_height();
            t.midi_connected = mst.connected ? 1 : 0;
            t.disp_physical = p4_display_is_physical_active() ? 1 : 0;
            t.midi_rx_packets = mst.rx_packets;
            snprintf(t.midi_device, sizeof(t.midi_device), "%.47s", mst.connected ? mst.product_name : "none");

            sdio_send_packet(P4_LINK_MSG_TELEMETRY, &t, sizeof(t));
        }

        /* Wake immediately on new frame or dirty control, else poll RX every 4-8 ms */
        uint32_t wait_ms = (s_fb_cur_band < s_fb_end_band) ? 2 : 6;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));
    }
}

esp_err_t p4_sdio_link_start(void)
{
    if (s_sdio_task) return ESP_OK; /* Idempotent */
    if (!s_tx_mux) {
        s_tx_mux = xSemaphoreCreateMutex();
    }

    /* Guarantee mandatory OTA is initialized even if caller skipped p4synth_init() */
    p4_ota_init();

    /* Register Virtual Display sink ONLY when mutually-exclusive display policy permits it!
     * (Physical display active -> virtual display skipped, WebUI knobs/switches/OTA stay active.) */
    if (!p4_display_is_physical_active() && p4_display_get_mode() != P4_DISPLAY_MODE_PHYSICAL) {
        p4_display_sink_t web_sink = {
            .name = "virtual_web_c6",
            .width = p4_display_width(),
            .height = p4_display_height(),
            .is_physical = false,
            .ctx = NULL,
            .flush_rect = virtual_display_flush_cb,
        };
        p4_display_register_sink(&web_sink);
    } else {
        ESP_LOGI(TAG, "WebSocket Virtual Display disabled (physical display active); WebUI controls & OTA active");
    }

    xTaskCreatePinnedToCore(sdio_link_task, "p4_sdio_link", 6144, NULL, 6, &s_sdio_task, 0);
    return ESP_OK;
}

bool p4_sdio_link_is_online(void)
{
    return s_online;
}

bool p4_sdio_link_set_wifi(const char *ssid, const char *pass)
{
    if (!ssid || ssid[0] == '\0') return false;
    p4_link_set_wifi_t wc = {0};
    snprintf(wc.ssid, sizeof(wc.ssid), "%.32s", ssid);
    snprintf(wc.pass, sizeof(wc.pass), "%.64s", pass ? pass : "");
    return sdio_send_packet(P4_LINK_MSG_SET_WIFI, &wc, sizeof(wc));
}

bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value)
{
    bool ok = false;
    portENTER_CRITICAL(&s_ctrl_spin);
    for (uint16_t i = 0; i < s_dirty_ctrl_count; i++) {
        if (s_dirty_ctrls[i].ctrl_id == ctrl_id) {
            s_dirty_ctrls[i].value = value;
            ok = true;
            break;
        }
    }
    if (!ok && s_dirty_ctrl_count < CTRL_DIRTY_MAX) {
        s_dirty_ctrls[s_dirty_ctrl_count].ctrl_id = ctrl_id;
        s_dirty_ctrls[s_dirty_ctrl_count].value = value;
        s_dirty_ctrl_count++;
        ok = true;
    }
    portEXIT_CRITICAL(&s_ctrl_spin);
    if (ok && s_sdio_task) {
        xTaskNotifyGive(s_sdio_task);
    }
    return ok;
}

void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx)
{
    s_key_cb = cb;
    s_key_cb_ctx = ctx;
}
