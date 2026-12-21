#include "p4synth/p4_sdio_link.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_usb_midi.h"
#include "p4synth/p4_display.h"
#include "p4synth/p4_controls.h"
#include "p4synth/p4_touch.h"
#include "p4synth/p4_ota.h"
#include "p4_link_proto.h"

#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "driver/sdmmc_host.h"
#include "driver/gpio.h"
#include "sdmmc_cmd.h"
#include "esp_serial_slave_link/essl_sdio.h"
#include "esp_log.h"
#include "esp_attr.h"

static const char *TAG = "p4_sdio_link";

static essl_handle_t s_essl = NULL;
static sdmmc_card_t s_card;
static SemaphoreHandle_t s_tx_mux = NULL;
static volatile bool s_online = false;
static volatile bool s_send_schema = false;
static volatile bool s_web_client_connected = false;
static volatile float    s_dirty_ctrl_val[64];
static volatile uint64_t s_dirty_ctrl_mask = 0;
#define FB_BAND_H 8
#define FB_MAX_BANDS 32
static uint32_t s_band_hash[FB_MAX_BANDS];
static bool s_band_valid[FB_MAX_BANDS];
static int s_fb_cur_band = 0;
static int s_fb_end_band = 0;
static int s_consec_err = 0;

static uint32_t hash_band(const uint16_t *px, size_t count)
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
static p4_sdio_key_cb_t s_key_cb = NULL;
static void *s_key_cb_ctx = NULL;

static DMA_ATTR __attribute__((aligned(64))) uint8_t s_tx_buf[P4_SDIO_BUF_SIZE];
static DMA_ATTR __attribute__((aligned(64))) uint8_t s_rx_buf[P4_SDIO_BUF_SIZE];

static bool sdio_send_packet(p4_link_msg_type_t type, const void *payload, uint16_t len)
{
    if (!s_online || !s_essl || sizeof(p4_link_hdr_t) + len > P4_SDIO_BUF_SIZE) {
        return false;
    }
    if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }

    p4_link_hdr_t *hdr = (p4_link_hdr_t *)s_tx_buf;
    hdr->magic0 = P4_LINK_MAGIC0;
    hdr->magic1 = P4_LINK_MAGIC1;
    hdr->type   = (uint8_t)type;
    hdr->flags  = 0;
    hdr->len    = len;
    if (payload && len > 0) {
        memcpy(s_tx_buf + sizeof(p4_link_hdr_t), payload, len);
    }

    size_t total = sizeof(p4_link_hdr_t) + len;
    esp_err_t err = essl_send_packet(s_essl, s_tx_buf, total, 100);
    if (err == ESP_OK) {
        s_consec_err = 0;
    } else if (++s_consec_err >= 6) {
        s_consec_err = 0;
        s_online = false;
        s_web_client_connected = false;
    }
    xSemaphoreGive(s_tx_mux);
    return (err == ESP_OK);
}

/* Non-blocking Virtual Display Sink: marks dirty 8-row bands; sdio_link_task
 * hashes each band, RLE-compresses changed bands (~15x smaller!), and streams
 * 1-2 compressed packets per tick interleaved with essl_get_packet(). */
static void virtual_display_flush_cb(void *ctx, int x, int y, int w, int h, const uint16_t *fb)
{
    (void)ctx; (void)x; (void)w; (void)fb;
    if (h <= 0) return;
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
}

/* PackBits Hybrid RLE (encoding = 2) for RGB565 scanlines:
 *   hdr & 0x80 != 0 : repeat (hdr & 0x7F) + 2 copies of next uint16_t LE (3 bytes total)
 *   hdr & 0x80 == 0 : literal (hdr & 0x7F) + 1 raw uint16_t LE pixels (1 + 2*cnt bytes)
 * Eliminates the 1.5x expansion of classic RLE on anti-aliased text/icons.
 * Returns compressed bytes written, or 0 if output buffer would overflow. */
static size_t rle_encode_rows(const uint16_t *fb, int fb_w, int y0, int rows, uint8_t *out, size_t cap)
{
    size_t o = 0;
    const uint16_t *p = fb + (size_t)y0 * (size_t)fb_w;
    size_t total = (size_t)fb_w * (size_t)rows;
    size_t i = 0;

    while (i < total) {
        /* Check for repeat run (>= 2 identical pixels) */
        uint16_t val = p[i];
        size_t run = 1;
        while (i + run < total && run < 129u && p[i + run] == val) {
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

        /* Otherwise accumulate a literal run until 128 pixels or a repeat of >= 3 */
        size_t lit_start = i;
        size_t lit_len = 1;
        i++;
        while (i < total && lit_len < 128u) {
            if (i + 2 < total && p[i] == p[i + 1] && p[i] == p[i + 2]) {
                break;
            }
            i++;
            lit_len++;
        }
        if (o + 1u + lit_len * 2u > cap) return 0;
        out[o++] = (uint8_t)(lit_len - 1u);
        memcpy(out + o, &p[lit_start], lit_len * sizeof(uint16_t));
        o += lit_len * 2u;
    }
    return o;
}

static void stream_fb_stripes(int max_pkts)
{
    if (!s_online || !s_web_client_connected || s_fb_cur_band >= s_fb_end_band) return;
    const uint16_t *fb = p4_display_fb();
    if (!fb) return;

    const int fb_w = (int)p4_display_width();
    const int fb_h = (int)p4_display_height();
    const size_t max_payload = P4_SDIO_BUF_SIZE - sizeof(p4_link_hdr_t) - sizeof(p4_link_fb_rect_hdr_t);
    static uint8_t chunk[P4_SDIO_BUF_SIZE - sizeof(p4_link_hdr_t)];

    int sent = 0;
    while (sent < max_pkts && s_fb_cur_band < s_fb_end_band && s_online) {
        int b = s_fb_cur_band;
        int y0 = b * FB_BAND_H;
        int bh = (y0 + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - y0);
        if (bh <= 0) { s_fb_cur_band++; continue; }

        uint32_t h = hash_band(fb + (size_t)y0 * (size_t)fb_w, (size_t)fb_w * (size_t)bh);
        if (s_band_valid[b] && s_band_hash[b] == h) {
            s_fb_cur_band++;
            continue; /* Band unchanged — 0 bytes sent! */
        }

        /* Pack up to 12 consecutive changed bands into a single PackBits RLE SDIO packet */
        int rows = bh;
        size_t rle_len = rle_encode_rows(fb, fb_w, y0, rows, chunk + sizeof(p4_link_fb_rect_hdr_t), max_payload);
        int bands_packed = 1;

        if (rle_len > 0) {
            while (b + bands_packed < s_fb_end_band && bands_packed < 16) {
                int nb = b + bands_packed;
                int ny = nb * FB_BAND_H;
                int nbh = (ny + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - ny);
                if (nbh <= 0) break;
                uint32_t nh = hash_band(fb + (size_t)ny * (size_t)fb_w, (size_t)fb_w * (size_t)nbh);
                if (s_band_valid[nb] && s_band_hash[nb] == nh) break;
                size_t add = rle_encode_rows(fb, fb_w, ny, nbh,
                                             chunk + sizeof(p4_link_fb_rect_hdr_t) + rle_len,
                                             max_payload - rle_len);
                if (add == 0) break;
                rle_len += add;
                rows += nbh;
                bands_packed++;
            }

            p4_link_fb_rect_hdr_t *rh = (p4_link_fb_rect_hdr_t *)chunk;
            rh->x = 0; rh->y = (uint16_t)y0; rh->w = (uint16_t)fb_w; rh->h = (uint16_t)rows;
            rh->encoding = 2; /* PackBits Hybrid RLE RGB565 */
            rh->reserved = 0;

            if (sdio_send_packet(P4_LINK_MSG_FB_RECT, chunk, (uint16_t)(sizeof(p4_link_fb_rect_hdr_t) + rle_len))) {
                for (int k = 0; k < bands_packed; k++) {
                    int kb = b + k;
                    int ky = kb * FB_BAND_H;
                    int kbh = (ky + FB_BAND_H <= fb_h) ? FB_BAND_H : (fb_h - ky);
                    s_band_hash[kb] = hash_band(fb + (size_t)ky * (size_t)fb_w, (size_t)fb_w * (size_t)kbh);
                    s_band_valid[kb] = true;
                }
                s_fb_cur_band += bands_packed;
                sent++;
            } else {
                break;
            }
        } else {
            /* Fallback to RAW 4-row stripes if a band is uncompressible */
            int half = bh > 4 ? 4 : bh;
            bool ok = true;
            for (int sub = 0; sub < bh && ok; sub += half) {
                int sh = (sub + half <= bh) ? half : (bh - sub);
                p4_link_fb_rect_hdr_t *rh = (p4_link_fb_rect_hdr_t *)chunk;
                rh->x = 0; rh->y = (uint16_t)(y0 + sub); rh->w = (uint16_t)fb_w; rh->h = (uint16_t)sh;
                rh->encoding = 0;
                rh->reserved = 0;
                memcpy(chunk + sizeof(p4_link_fb_rect_hdr_t),
                       fb + (size_t)(y0 + sub) * (size_t)fb_w,
                       (size_t)fb_w * (size_t)sh * sizeof(uint16_t));
                ok = sdio_send_packet(P4_LINK_MSG_FB_RECT, chunk,
                                      (uint16_t)(sizeof(p4_link_fb_rect_hdr_t) + (size_t)fb_w * (size_t)sh * sizeof(uint16_t)));
                sent++;
            }
            if (ok) {
                s_band_hash[b] = h;
                s_band_valid[b] = true;
                s_fb_cur_band++;
            } else {
                break;
            }
        }
    }
}

static esp_err_t init_sdio_host_once(void)
{
    static bool host_ready = false;
    if (!host_ready) {
        sdmmc_host_t host = SDMMC_HOST_DEFAULT();
        host.slot = SDMMC_HOST_SLOT_1;
        host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
        host.max_freq_khz = 10000; /* 10 MHz 4-bit SDIO (40 Mbps, high signal margin with C6 Wi-Fi TX) */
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

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.flags = SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
    host.max_freq_khz = 10000;

    esp_err_t err = sdmmc_card_init(&host, &s_card);
    if (err != ESP_OK) {
        return err;
    }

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

static void handle_rx_packet(const uint8_t *buf, size_t len)
{
    if (len < sizeof(p4_link_hdr_t)) return;
    const p4_link_hdr_t *hdr = (const p4_link_hdr_t *)buf;
    if (hdr->magic0 != P4_LINK_MAGIC0 || hdr->magic1 != P4_LINK_MAGIC1) return;
    if (sizeof(p4_link_hdr_t) + hdr->len > len) return;

    const uint8_t *payload = buf + sizeof(p4_link_hdr_t);
    if (hdr->type == P4_LINK_MSG_CTRL_SET && hdr->len >= sizeof(p4_link_ctrl_set_t)) {
        s_web_client_connected = true;
        p4_link_ctrl_set_t cs;
        memcpy(&cs, payload, sizeof(cs));
        p4_ctrl_set_value(cs.ctrl_id, cs.value, P4_CTRL_SRC_WEBUI);
    } else if (hdr->type == P4_LINK_MSG_KEY_EVENT && hdr->len >= sizeof(p4_link_key_event_t)) {
        s_web_client_connected = true;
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
    } else if (hdr->type == P4_LINK_MSG_TOUCH_EVENT && hdr->len >= sizeof(p4_link_touch_event_t)) {
        s_web_client_connected = true;
        p4_link_touch_event_t te;
        memcpy(&te, payload, sizeof(te));
        p4_touch_inject_point(P4_TOUCH_SRC_WEBUI, te.pointer_id, te.x, te.y,
                              (float)te.pressure / 4095.0f, te.pressed != 0);
    } else if (hdr->type == P4_LINK_MSG_SLOT_SWITCH && hdr->len >= 1) {
        uint8_t slot_idx = payload[0];
        ESP_LOGI(TAG, "Web UI requested synth slot switch -> ota_%u", (unsigned)slot_idx);
        p4_ota_switch_slot(slot_idx);
    } else if (hdr->type == P4_LINK_MSG_P4_OTA && hdr->len >= sizeof(p4_link_ota_hdr_t)) {
        p4_link_ota_hdr_t oh;
        memcpy(&oh, payload, sizeof(oh));
        const uint8_t *chunk = payload + sizeof(p4_link_ota_hdr_t);
        size_t chunk_len = hdr->len - sizeof(p4_link_ota_hdr_t);
        esp_err_t err = ESP_OK;
        if (oh.cmd == P4_OTA_CMD_BEGIN) {
            err = p4_ota_begin(oh.slot, oh.total_size);
        } else if (oh.cmd == P4_OTA_CMD_DATA) {
            err = p4_ota_write(chunk, chunk_len);
        } else if (oh.cmd == P4_OTA_CMD_END_BOOT || oh.cmd == P4_OTA_CMD_END_NO_BOOT) {
            p4_link_ota_ack_t ack = { .seq = oh.seq, .status = 0 };
            err = p4_ota_end(false);
            ack.status = (err == ESP_OK) ? 0 : -1;
            sdio_send_packet(P4_LINK_MSG_P4_OTA_ACK, &ack, sizeof(ack));
            if (err == ESP_OK) {
                /* Refresh slot list on C6 before optional reboot */
                static char sl_buf[512];
                size_t sl_len = p4_ota_serialize_slots_json(sl_buf, sizeof(sl_buf));
                if (sl_len > 0) sdio_send_packet(P4_LINK_MSG_SLOT_LIST, sl_buf, (uint16_t)sl_len);
                if (oh.cmd == P4_OTA_CMD_END_BOOT) {
                    p4_ota_switch_slot(oh.slot);
                }
            }
            return;
        } else if (oh.cmd == P4_OTA_CMD_ABORT) {
            p4_ota_abort();
        }
        p4_link_ota_ack_t ack = { .seq = oh.seq, .status = (err == ESP_OK) ? 0 : -1 };
        sdio_send_packet(P4_LINK_MSG_P4_OTA_ACK, &ack, sizeof(ack));
    } else if (hdr->type == P4_LINK_MSG_PING) {
        s_web_client_connected = true;
        s_send_schema = true;
        memset(s_band_valid, 0, sizeof(s_band_valid));
        s_fb_cur_band = 0;
        s_fb_end_band = (p4_display_height() + FB_BAND_H - 1) / FB_BAND_H;
        if (s_fb_end_band > FB_MAX_BANDS) s_fb_end_band = FB_MAX_BANDS;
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
    TickType_t last_disp = 0;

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
                ESP_LOGI(TAG, "4-bit SDIO link to ESP32-C6 ONLINE (GPIO14-19 @ 10 MHz)");
            } else {
                vTaskDelay(pdMS_TO_TICKS(1000));
                continue;
            }
        }

        /* 1. Drain ALL pending incoming C6 Web UI packets FIRST (<15 ms button/key latency!) */
        for (int rx_i = 0; rx_i < 8; rx_i++) {
            size_t rx_len = 0;
            esp_err_t rerr = ESP_ERR_TIMEOUT;
            if (xSemaphoreTake(s_tx_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
                rerr = essl_get_packet(s_essl, s_rx_buf, sizeof(s_rx_buf), &rx_len, 2);
                xSemaphoreGive(s_tx_mux);
            }
            if (rerr == ESP_OK && rx_len > 0) {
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

        /* 2. Send schema + initial LEDs if requested */
        if (s_send_schema) {
            s_send_schema = false;
            static char schema_buf[P4_SDIO_BUF_SIZE - sizeof(p4_link_hdr_t)];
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
        }

        /* While wireless P4 OTA is streaming, skip display/telemetry traffic to maximize flash speed */
        if (p4_ota_is_active()) {
            vTaskDelay(pdMS_TO_TICKS(1));
            continue;
        }

        /* 3. Stream up to 6 PackBits RLE display packets per tick (interleaved with RX!) */
        stream_fb_stripes(6);

        /* 4. Harvest dirty display bands & LED updates @ ~30 Hz (33 ms) */
        TickType_t now = xTaskGetTickCount();
        if ((now - last_disp) >= pdMS_TO_TICKS(33)) {
            last_disp = now;
            if (s_web_client_connected && s_fb_cur_band >= s_fb_end_band) {
                p4_display_flush(false);
            }
            if (p4_controls_leds_dirty()) {
                static char led_buf[512];
                size_t llen = p4_controls_serialize_leds(led_buf, sizeof(led_buf));
                if (llen > 0) sdio_send_packet(P4_LINK_MSG_LED_STATE, led_buf, (uint16_t)llen);
            }
            /* Coalesced 30 Hz bidirectional knob/fader/switch sync (zero MIDI/SDIO contention!) */
            uint64_t cmask = __atomic_exchange_n(&s_dirty_ctrl_mask, 0ULL, __ATOMIC_ACQ_REL);
            if (cmask && s_web_client_connected) {
                for (uint16_t cid = 0; cid < 64 && cmask; cid++) {
                    if (cmask & (1ULL << cid)) {
                        cmask &= ~(1ULL << cid);
                        p4_link_ctrl_set_t cs = {
                            .ctrl_id = cid,
                            .reserved = 0,
                            .value = s_dirty_ctrl_val[cid],
                        };
                        sdio_send_packet(P4_LINK_MSG_CTRL_SET, &cs, sizeof(cs));
                    }
                }
            }
        }

        /* 5. Send DSP/MIDI telemetry @ 10 Hz (100 ms) */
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
            t.midi_rx_packets = mst.rx_packets;
            snprintf(t.midi_device, sizeof(t.midi_device), "%.47s", mst.connected ? mst.product_name : "none");

            sdio_send_packet(P4_LINK_MSG_TELEMETRY, &t, sizeof(t));
        }

        /* Fast 5 ms cadence while actively flushing display bands, 10 ms when idle */
        vTaskDelay(pdMS_TO_TICKS((s_fb_cur_band < s_fb_end_band) ? 5 : 10));
    }
}

esp_err_t p4_sdio_link_start(void)
{
    if (!s_tx_mux) {
        s_tx_mux = xSemaphoreCreateMutex();
    }

    p4_display_sink_t web_sink = {
        .name = "virtual_web_c6",
        .width = p4_display_width(),
        .height = p4_display_height(),
        .ctx = NULL,
        .flush_rect = virtual_display_flush_cb,
    };
    p4_display_register_sink(&web_sink);

    xTaskCreatePinnedToCore(sdio_link_task, "p4_sdio_link", 6144, NULL, 6, NULL, 0);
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
    if (ctrl_id >= 64) return false;
    s_dirty_ctrl_val[ctrl_id] = value;
    __atomic_fetch_or(&s_dirty_ctrl_mask, (1ULL << ctrl_id), __ATOMIC_RELEASE);
    return true;
}

void p4_sdio_link_set_key_cb(p4_sdio_key_cb_t cb, void *ctx)
{
    s_key_cb = cb;
    s_key_cb_ctx = ctx;
}
