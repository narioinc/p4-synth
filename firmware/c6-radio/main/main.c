#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_wifi.h"
#include "esp_ota_ops.h"
#include "esp_http_server.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "mdns.h"
#include "driver/sdio_slave.h"
#include "lwip/sockets.h"

#include "p4_link_proto.h"

extern const uint8_t webui_html_gz_start[] asm("_binary_webui_bundle_html_gz_start");
extern const uint8_t webui_html_gz_end[]   asm("_binary_webui_bundle_html_gz_end");

static const char *TAG = "p4_c6_radio";
static void delayed_reboot_task(void *arg);

#ifndef P4_DEFAULT_WIFI_SSID
#define P4_DEFAULT_WIFI_SSID ""
#endif
#ifndef P4_DEFAULT_WIFI_PASS
#define P4_DEFAULT_WIFI_PASS ""
#endif

#define AP_FALLBACK_SSID  "P4-1-Synth-Setup"
#define MDNS_HOSTNAME     "p4-synth"

/* ============================================================================
 * WebSocket Client Tracking
 * ============================================================================ */
#define MAX_WS_CLIENTS 4
static httpd_handle_t s_httpd = NULL;
static SemaphoreHandle_t s_ws_tx_mux = NULL;
static SemaphoreHandle_t s_sdio_tx_mux = NULL;
static int s_ws_fds[MAX_WS_CLIENTS] = {-1, -1, -1, -1};
static int s_last_notified_clients = -1;
static p4_link_telemetry_t s_telem;
static bool s_has_telem = false;
static char s_schema_json[4096];
static size_t s_schema_len = 0;
static char s_leds_json[512];
static size_t s_leds_len = 0;
static char s_slots_json[512] = "{\"slots\":[]}";
static size_t s_slots_len = 12;
static char s_sd_fw_json[10240] = "{\"mounted\":false,\"has_sd_slot\":false,\"firmwares\":[]}";
static size_t s_sd_fw_len = 53;
static SemaphoreHandle_t s_sd_fw_sem = NULL;
static SemaphoreHandle_t s_p4_ota_ack_sem = NULL;
static volatile uint16_t s_p4_ota_ack_seq = 0;
static volatile int16_t  s_p4_ota_ack_status = 0;

static bool sdio_send_frame(p4_link_msg_type_t type, const void *payload, uint16_t len);

static int ws_client_count(void)
{
    int n = 0;
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] >= 0) n++;
    }
    return n;
}

static void notify_p4_client_count(void)
{
    int cnt = ws_client_count();
    if (cnt != s_last_notified_clients) {
        s_last_notified_clients = cnt;
        uint8_t c = (uint8_t)cnt;
        sdio_send_frame(P4_LINK_MSG_CLIENT_STATE, &c, 1);
        /* Dynamic Wi-Fi power-save: zero-latency WIFI_PS_NONE while a browser WS is active,
         * cool WIFI_PS_MIN_MODEM when no browser is connected. */
        wifi_mode_t mode = WIFI_MODE_NULL;
        if (esp_wifi_get_mode(&mode) == ESP_OK && (mode == WIFI_MODE_STA || mode == WIFI_MODE_APSTA)) {
            esp_wifi_set_ps(cnt > 0 ? WIFI_PS_NONE : WIFI_PS_MIN_MODEM);
        }
    }
}

static void ws_add_client(int fd)
{
    int nodelay = 1;
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &nodelay, sizeof(nodelay));
    /* Bounded 25 ms send timeout prevents a stalled/background browser tab from blocking sdio_rx! */
    struct timeval tv = { .tv_sec = 0, .tv_usec = 25000 };
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) return;
    }
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] < 0) {
            s_ws_fds[i] = fd;
            notify_p4_client_count();
            return;
        }
    }
    s_ws_fds[0] = fd;
    notify_p4_client_count();
}

static void ws_remove_client(int fd)
{
    bool changed = false;
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        if (s_ws_fds[i] == fd) {
            s_ws_fds[i] = -1;
            changed = true;
        }
    }
    if (changed) notify_p4_client_count();
}

static void ws_broadcast(httpd_ws_type_t type, const uint8_t *payload, size_t len)
{
    if (!s_httpd || !s_ws_tx_mux || len == 0) return;
    if (xSemaphoreTake(s_ws_tx_mux, pdMS_TO_TICKS(35)) != pdTRUE) return;
    httpd_ws_frame_t frame = {
        .final = true,
        .fragmented = false,
        .type = type,
        .payload = (uint8_t *)payload,
        .len = len,
    };
    bool removed = false;
    for (int i = 0; i < MAX_WS_CLIENTS; i++) {
        int fd = s_ws_fds[i];
        if (fd < 0) continue;
        httpd_ws_client_info_t info = httpd_ws_get_fd_info(s_httpd, fd);
        if (info == HTTPD_WS_CLIENT_INVALID) {
            s_ws_fds[i] = -1;
            removed = true;
            continue;
        }
        if (info != HTTPD_WS_CLIENT_WEBSOCKET) {
            continue;
        }
        esp_err_t serr = httpd_ws_send_frame_async(s_httpd, fd, &frame);
        if (serr != ESP_OK) {
            s_ws_fds[i] = -1;
            removed = true;
        }
    }
    xSemaphoreGive(s_ws_tx_mux);
    if (removed) notify_p4_client_count();
}

/* ============================================================================
 * 4-bit SDIO Slave Link to ESP32-P4
 * ============================================================================ */
#define SDIO_RX_BUFS 16
#define SDIO_TX_BUFS 16
#define SDIO_TX_CTRL_SIZE 256

static WORD_ALIGNED_ATTR DMA_ATTR uint8_t s_rx_bufs[SDIO_RX_BUFS][P4_SDIO_BUF_SIZE];
static WORD_ALIGNED_ATTR DMA_ATTR uint8_t s_tx_bufs[SDIO_TX_BUFS][SDIO_TX_CTRL_SIZE];
static WORD_ALIGNED_ATTR DMA_ATTR uint8_t s_tx_ota_buf[P4_SDIO_BUF_SIZE];
static bool s_tx_in_use[SDIO_TX_BUFS];
static bool s_tx_ota_in_use = false;
static bool s_sdio_started = false;

static void reclaim_tx_bufs_locked(void)
{
    void *arg = NULL;
    while (sdio_slave_send_get_finished(&arg, 0) == ESP_OK) {
        uintptr_t idx = (uintptr_t)arg;
        if (idx == 0xFFFFu) s_tx_ota_in_use = false;
        else if (idx < SDIO_TX_BUFS) s_tx_in_use[idx] = false;
    }
}

static bool sdio_send_frame(p4_link_msg_type_t type, const void *payload, uint16_t len)
{
    if (!s_sdio_started || !s_sdio_tx_mux || sizeof(p4_link_hdr_t) + len > P4_SDIO_BUF_SIZE) return false;
    if (xSemaphoreTake(s_sdio_tx_mux, pdMS_TO_TICKS(50)) != pdTRUE) return false;

    reclaim_tx_bufs_locked();
    size_t total = sizeof(p4_link_hdr_t) + len;
    uint8_t *dst = NULL;
    void *tag = NULL;

    if (total > SDIO_TX_CTRL_SIZE) {
        /* Large OTA / Wi-Fi payload uses dedicated 4 KB DMA buffer */
        for (int tries = 0; tries < 20 && s_tx_ota_in_use; tries++) {
            xSemaphoreGive(s_sdio_tx_mux);
            vTaskDelay(pdMS_TO_TICKS(1));
            if (xSemaphoreTake(s_sdio_tx_mux, pdMS_TO_TICKS(50)) != pdTRUE) return false;
            reclaim_tx_bufs_locked();
        }
        if (s_tx_ota_in_use) { xSemaphoreGive(s_sdio_tx_mux); return false; }
        dst = s_tx_ota_buf;
        tag = (void *)(uintptr_t)0xFFFFu;
    } else {
        int slot = -1;
        for (int tries = 0; tries < 5 && slot < 0; tries++) {
            for (int i = 0; i < SDIO_TX_BUFS; i++) {
                if (!s_tx_in_use[i]) { slot = i; break; }
            }
            if (slot < 0) {
                xSemaphoreGive(s_sdio_tx_mux);
                vTaskDelay(pdMS_TO_TICKS(1));
                if (xSemaphoreTake(s_sdio_tx_mux, pdMS_TO_TICKS(50)) != pdTRUE) return false;
                reclaim_tx_bufs_locked();
            }
        }
        if (slot < 0) { xSemaphoreGive(s_sdio_tx_mux); return false; }
        dst = s_tx_bufs[slot];
        tag = (void *)(uintptr_t)slot;
    }

    p4_link_hdr_t *hdr = (p4_link_hdr_t *)dst;
    hdr->magic0 = P4_LINK_MAGIC0;
    hdr->magic1 = P4_LINK_MAGIC1;
    hdr->type   = (uint8_t)type;
    hdr->flags  = 0;
    hdr->len    = len;
    if (payload && len > 0) {
        memcpy(dst + sizeof(p4_link_hdr_t), payload, len);
    }

    esp_err_t err = sdio_slave_send_queue(dst, total, tag, pdMS_TO_TICKS(10));
    if (err == ESP_OK) {
        if ((uintptr_t)tag == 0xFFFFu) s_tx_ota_in_use = true;
        else s_tx_in_use[(uintptr_t)tag] = true;
    }
    xSemaphoreGive(s_sdio_tx_mux);
    return (err == ESP_OK);
}

static void sdio_slave_rx_task(void *arg)
{
    (void)arg;
    static uint8_t pkt_copy[P4_SDIO_BUF_SIZE];
    static uint8_t ws_bin[P4_SDIO_BUF_SIZE];
    char json_buf[256];

    while (1) {
        sdio_slave_buf_handle_t hdl = NULL;
        uint8_t *ptr = NULL;
        size_t len = 0;
        if (sdio_slave_recv(&hdl, &ptr, &len, portMAX_DELAY) != ESP_OK) {
            continue;
        }
        if (len > sizeof(pkt_copy)) len = sizeof(pkt_copy);
        memcpy(pkt_copy, ptr, len);
        /* Immediately return DMA buffer to SDIO slave BEFORE any Wi-Fi/TCP work! */
        sdio_slave_recv_load_buf(hdl);

        if (len >= sizeof(p4_link_hdr_t)) {
            const p4_link_hdr_t *hdr = (const p4_link_hdr_t *)pkt_copy;
            if (hdr->magic0 == P4_LINK_MAGIC0 && hdr->magic1 == P4_LINK_MAGIC1 &&
                sizeof(p4_link_hdr_t) + hdr->len <= len) {
                const uint8_t *payload = pkt_copy + sizeof(p4_link_hdr_t);

                if (hdr->type == P4_LINK_MSG_TELEMETRY && hdr->len >= sizeof(p4_link_telemetry_t)) {
                    memcpy(&s_telem, payload, sizeof(s_telem));
                    s_telem.midi_device[sizeof(s_telem.midi_device) - 1] = '\0';
                    s_has_telem = true;
                    int n = snprintf(json_buf, sizeof(json_buf),
                                     "{\"type\":\"telem\",\"cpu\":%.2f,\"peak\":%.2f,"
                                     "\"pk_l\":%.2f,\"pk_r\":%.2f,\"xruns\":%lu,"
                                     "\"midi_ok\":%u,\"disp_phys\":%u,\"midi_dev\":\"%s\"}",
                                     s_telem.cpu_load_pct, s_telem.cpu_peak_pct,
                                     s_telem.peak_l, s_telem.peak_r,
                                     (unsigned long)s_telem.xruns,
                                     (unsigned)s_telem.midi_connected,
                                     (unsigned)s_telem.disp_physical,
                                     s_telem.midi_device);
                    if (n > 0) {
                        ws_broadcast(HTTPD_WS_TYPE_TEXT, (const uint8_t *)json_buf, (size_t)n);
                    }
                } else if (hdr->type == P4_LINK_MSG_FB_RECT && hdr->len > sizeof(p4_link_fb_rect_hdr_t)) {
                    /* Forward binary rect packet only when at least one browser WS is open */
                    if (ws_client_count() > 0 && 1 + hdr->len <= sizeof(ws_bin)) {
                        ws_bin[0] = (uint8_t)P4_LINK_MSG_FB_RECT;
                        memcpy(ws_bin + 1, payload, hdr->len);
                        ws_broadcast(HTTPD_WS_TYPE_BINARY, ws_bin, 1 + hdr->len);
                    }
                } else if (hdr->type == P4_LINK_MSG_CTRL_BATCH && hdr->len >= sizeof(p4_link_ctrl_batch_hdr_t)) {
                    /* Zero-JSON binary batch forwarding (up to 128 controls in 1 WS binary frame!) */
                    if (ws_client_count() > 0 && 1 + hdr->len <= sizeof(ws_bin)) {
                        ws_bin[0] = (uint8_t)P4_LINK_MSG_CTRL_BATCH;
                        memcpy(ws_bin + 1, payload, hdr->len);
                        ws_broadcast(HTTPD_WS_TYPE_BINARY, ws_bin, 1 + hdr->len);
                    }
                } else if (hdr->type == P4_LINK_MSG_CTRL_SET && hdr->len >= sizeof(p4_link_ctrl_set_t)) {
                    p4_link_ctrl_set_t cs;
                    memcpy(&cs, payload, sizeof(cs));
                    int n = snprintf(json_buf, sizeof(json_buf),
                                     "{\"type\":\"ctrl\",\"id\":%u,\"v\":%.3f}",
                                     (unsigned)cs.ctrl_id, cs.value);
                    if (n > 0) ws_broadcast(HTTPD_WS_TYPE_TEXT, (const uint8_t *)json_buf, (size_t)n);
                } else if (hdr->type == P4_LINK_MSG_SCHEMA && hdr->len < sizeof(s_schema_json)) {
                    memcpy(s_schema_json, payload, hdr->len);
                    s_schema_json[hdr->len] = '\0';
                    s_schema_len = hdr->len;
                    ws_broadcast(HTTPD_WS_TYPE_TEXT, (const uint8_t *)s_schema_json, s_schema_len);
                } else if (hdr->type == P4_LINK_MSG_LED_STATE && hdr->len > 0 && hdr->len < sizeof(s_leds_json)) {
                    memcpy(s_leds_json, payload, hdr->len);
                    s_leds_json[hdr->len] = '\0';
                    s_leds_len = hdr->len;
                    ws_broadcast(HTTPD_WS_TYPE_TEXT, (const uint8_t *)s_leds_json, s_leds_len);
                } else if (hdr->type == P4_LINK_MSG_SLOT_LIST && hdr->len > 0 && hdr->len < sizeof(s_slots_json)) {
                    memcpy(s_slots_json, payload, hdr->len);
                    s_slots_json[hdr->len] = '\0';
                    s_slots_len = hdr->len;
                } else if (hdr->type == P4_LINK_MSG_SD_FW_LIST && hdr->len > 0) {
                    if (!(hdr->flags & P4_LINK_FLAG_CHUNK_CONT)) {
                        s_sd_fw_len = 0;
                    }
                    size_t avail = (s_sd_fw_len < sizeof(s_sd_fw_json) - 1) ? (sizeof(s_sd_fw_json) - 1 - s_sd_fw_len) : 0;
                    size_t take = (hdr->len < avail) ? hdr->len : avail;
                    if (take > 0) {
                        memcpy(s_sd_fw_json + s_sd_fw_len, payload, take);
                        s_sd_fw_len += take;
                    }
                    s_sd_fw_json[s_sd_fw_len] = '\0';
                    if (!(hdr->flags & P4_LINK_FLAG_CHUNK_MORE) && s_sd_fw_sem) {
                        xSemaphoreGive(s_sd_fw_sem);
                    }
                } else if (hdr->type == P4_LINK_MSG_P4_OTA_ACK && hdr->len >= sizeof(p4_link_ota_ack_t)) {
                    p4_link_ota_ack_t ack;
                    memcpy(&ack, payload, sizeof(ack));
                    s_p4_ota_ack_seq = ack.seq;
                    s_p4_ota_ack_status = ack.status;
                    if (s_p4_ota_ack_sem) xSemaphoreGive(s_p4_ota_ack_sem);
                } else if (hdr->type == P4_LINK_MSG_SET_WIFI && hdr->len >= sizeof(p4_link_set_wifi_t)) {
                    p4_link_set_wifi_t wc;
                    memcpy(&wc, payload, sizeof(wc));
                    wc.ssid[sizeof(wc.ssid) - 1] = '\0';
                    wc.pass[sizeof(wc.pass) - 1] = '\0';
                    if (wc.ssid[0] != '\0') {
                        nvs_handle_t nvs;
                        if (nvs_open("wifi_cfg", NVS_READWRITE, &nvs) == ESP_OK) {
                            nvs_set_str(nvs, "ssid", wc.ssid);
                            nvs_set_str(nvs, "pass", wc.pass);
                            nvs_commit(nvs);
                            nvs_close(nvs);
                        }
                        char ack[96];
                        snprintf(ack, sizeof(ack), "Saved Wi-Fi '%s' via SDIO; rebooting C6...", wc.ssid);
                        sdio_send_frame(P4_LINK_MSG_LOG, ack, (uint16_t)strlen(ack));
                        xTaskCreate(delayed_reboot_task, "sdio_wifi_rb", 2048, NULL, 5, NULL);
                    }
                }
            }
        }
    }
}

static void init_sdio_slave(void)
{
    if (!s_sdio_tx_mux) {
        s_sdio_tx_mux = xSemaphoreCreateMutex();
    }
    sdio_slave_config_t cfg = {
        .sending_mode = SDIO_SLAVE_SEND_PACKET,
        .send_queue_size = SDIO_TX_BUFS + 2,
        .recv_buffer_size = P4_SDIO_BUF_SIZE,
        .timing = SDIO_SLAVE_TIMING_PSEND_PSAMPLE,
    };
    ESP_ERROR_CHECK(sdio_slave_initialize(&cfg));
    for (int i = 0; i < SDIO_RX_BUFS; i++) {
        sdio_slave_buf_handle_t h = sdio_slave_recv_register_buf(s_rx_bufs[i]);
        ESP_ERROR_CHECK(sdio_slave_recv_load_buf(h));
    }
    ESP_ERROR_CHECK(sdio_slave_start());
    s_sdio_started = true;
    xTaskCreate(sdio_slave_rx_task, "sdio_rx", 4096, NULL, 5, NULL);
    ESP_LOGI(TAG, "4-bit SDIO Slave ready (buf=%d bytes)", P4_SDIO_BUF_SIZE);
}

/* ============================================================================
 * Wi-Fi STA + SoftAP Captive Portal + mDNS (p4-synth.local)
 * ============================================================================ */
static EventGroupHandle_t s_wifi_ev;
#define WIFI_CONNECTED_BIT BIT0
#define WIFI_FAIL_BIT      BIT1
static int s_retry_cnt = 0;
static int s_last_disconn_reason = 0;
static char s_tried_ssid[33] = {0};

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;
        s_last_disconn_reason = ev ? ev->reason : -1;
        if (s_retry_cnt < 10) {
            s_retry_cnt++;
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_wifi_ev, WIFI_FAIL_BIT);
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "Wi-Fi STA connected, IP=" IPSTR, IP2STR(&ev->ip_info.ip));
        s_retry_cnt = 0;
        xEventGroupSetBits(s_wifi_ev, WIFI_CONNECTED_BIT);
    }
}

static void start_mdns(void)
{
    ESP_ERROR_CHECK(mdns_init());
    ESP_ERROR_CHECK(mdns_hostname_set(MDNS_HOSTNAME));
    ESP_ERROR_CHECK(mdns_instance_name_set("P4-1 Synth"));
    mdns_service_add("P4-1 Synth Web UI", "_http", "_tcp", 80, NULL, 0);
    ESP_LOGI(TAG, "mDNS active: http://%s.local", MDNS_HOSTNAME);
}

static bool try_sta_connect(const char *ssid, const char *pass)
{
    if (!ssid || ssid[0] == '\0') return false;
    snprintf(s_tried_ssid, sizeof(s_tried_ssid), "%.32s", ssid);
    s_retry_cnt = 0;
    xEventGroupClearBits(s_wifi_ev, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT);

    ESP_LOGI(TAG, "Connecting to Wi-Fi SSID='%s'...", ssid);
    wifi_config_t sta = {0};
    snprintf((char *)sta.sta.ssid, sizeof(sta.sta.ssid), "%.31s", ssid);
    snprintf((char *)sta.sta.password, sizeof(sta.sta.password), "%.63s", pass ? pass : "");
    if (pass && pass[0] != '\0') {
        sta.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;
    }
    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta));
    ESP_ERROR_CHECK(esp_wifi_start());

    EventBits_t bits = xEventGroupWaitBits(s_wifi_ev, WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
                                           pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    if (bits & WIFI_CONNECTED_BIT) {
        /* Disable modem sleep for ultra-low-latency WebSocket display streaming */
        esp_wifi_set_ps(WIFI_PS_NONE);
        return true;
    }
    esp_wifi_stop();
    return false;
}

static void init_wifi(void)
{
    s_wifi_ev = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t wcfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&wcfg));
    ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

    char n_ssid[33] = {0}, n_pass[65] = {0};
    nvs_handle_t nvs;
    if (nvs_open("wifi_cfg", NVS_READONLY, &nvs) == ESP_OK) {
        size_t sl = sizeof(n_ssid), pl = sizeof(n_pass);
        nvs_get_str(nvs, "ssid", n_ssid, &sl);
        nvs_get_str(nvs, "pass", n_pass, &pl);
        nvs_close(nvs);
    }

    bool connected = try_sta_connect(n_ssid, n_pass);
    if (!connected && P4_DEFAULT_WIFI_SSID[0] != '\0' && strcmp(n_ssid, P4_DEFAULT_WIFI_SSID) != 0) {
        connected = try_sta_connect(P4_DEFAULT_WIFI_SSID, P4_DEFAULT_WIFI_PASS);
        if (connected && nvs_open("wifi_cfg", NVS_READWRITE, &nvs) == ESP_OK) {
            nvs_set_str(nvs, "ssid", P4_DEFAULT_WIFI_SSID);
            nvs_set_str(nvs, "pass", P4_DEFAULT_WIFI_PASS);
            nvs_commit(nvs);
            nvs_close(nvs);
        }
    }

    if (!connected) {
        ESP_LOGW(TAG, "Starting SoftAP '%s' for Wi-Fi provisioning (last_reason=%d)",
                 AP_FALLBACK_SSID, s_last_disconn_reason);
        wifi_config_t ap = {
            .ap = {
                .ssid = AP_FALLBACK_SSID,
                .ssid_len = sizeof(AP_FALLBACK_SSID) - 1,
                .channel = 1,
                .max_connection = 4,
                .authmode = WIFI_AUTH_OPEN,
            },
        };
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap));
        ESP_ERROR_CHECK(esp_wifi_start());
    }

    start_mdns();

    char msg[128];
    if (connected) {
        esp_netif_ip_info_t ip = {0};
        esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
        if (netif) esp_netif_get_ip_info(netif, &ip);
        snprintf(msg, sizeof(msg), "C6 Wi-Fi STA OK: http://%s.local (IP=" IPSTR ")",
                 MDNS_HOSTNAME, IP2STR(&ip.ip));
    } else {
        snprintf(msg, sizeof(msg), "C6 Wi-Fi AP fallback '%s' (tried='%s' reason=%d)",
                 AP_FALLBACK_SSID, s_tried_ssid, s_last_disconn_reason);
    }
    sdio_send_frame(P4_LINK_MSG_LOG, msg, (uint16_t)strlen(msg));
}

/* ============================================================================
 * HTTP + WebSocket + Wi-Fi Provisioning + C6 OTA Server
 * ============================================================================ */
static void delayed_reboot_task(void *arg)
{
    (void)arg;
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();
}

static bool json_get_str(const char *json, const char *key, char *out, size_t out_len)
{
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p) return false;
    p = strchr(p + strlen(pat), ':');
    if (!p) return false;
    p = strchr(p, '"');
    if (!p) return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_len) {
        out[i++] = *p++;
    }
    out[i] = '\0';
    return true;
}

static esp_err_t index_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
    httpd_resp_set_hdr(req, "Cache-Control", "no-cache");
    return httpd_resp_send(req, (const char *)webui_html_gz_start,
                           (ssize_t)(webui_html_gz_end - webui_html_gz_start));
}

static esp_err_t status_get_handler(httpd_req_t *req)
{
    char buf[320];
    int n = snprintf(buf, sizeof(buf),
                     "{\"device\":\"p4-1-synth\",\"has_telem\":%s,\"cpu\":%.2f,\"xruns\":%lu,"
                     "\"midi\":\"%s\",\"schema_len\":%u,\"ws_clients\":%d,"
                     "\"tried_ssid\":\"%s\",\"last_reason\":%d}",
                     s_has_telem ? "true" : "false",
                     s_telem.cpu_load_pct,
                     (unsigned long)s_telem.xruns,
                     s_telem.midi_connected ? s_telem.midi_device : "none",
                     (unsigned)s_schema_len,
                     ws_client_count(),
                     s_tried_ssid,
                     s_last_disconn_reason);
    httpd_resp_set_type(req, "application/json");
    return httpd_resp_send(req, buf, n);
}

static esp_err_t ws_handler(httpd_req_t *req)
{
    int fd = httpd_req_to_sockfd(req);
    ws_add_client(fd);

    httpd_ws_frame_t pkt = {0};
    if (httpd_ws_recv_frame(req, &pkt, 0) != ESP_OK || pkt.len == 0 || pkt.len > 256) {
        return ESP_OK;
    }
    uint8_t buf[256];
    pkt.payload = buf;
    if (httpd_ws_recv_frame(req, &pkt, pkt.len) != ESP_OK) {
        ws_remove_client(httpd_req_to_sockfd(req));
        return ESP_FAIL;
    }

    if (pkt.type == HTTPD_WS_TYPE_BINARY && pkt.len >= 1) {
        uint8_t msg_type = buf[0];
        if (msg_type == P4_LINK_MSG_PING) {
            ws_add_client(httpd_req_to_sockfd(req));
            /* Forward PING straight to P4 for fresh live schema/LED/slot snapshot (no stale boot cache jump!) */
            if (s_has_telem && s_ws_tx_mux && xSemaphoreTake(s_ws_tx_mux, pdMS_TO_TICKS(35)) == pdTRUE) {
                char tbuf[256];
                int tn = snprintf(tbuf, sizeof(tbuf),
                                  "{\"type\":\"telem\",\"cpu\":%.2f,\"peak\":%.2f,"
                                  "\"pk_l\":%.2f,\"pk_r\":%.2f,\"xruns\":%lu,"
                                  "\"midi_ok\":%u,\"disp_phys\":%u,\"midi_dev\":\"%s\"}",
                                  s_telem.cpu_load_pct, s_telem.cpu_peak_pct,
                                  s_telem.peak_l, s_telem.peak_r,
                                  (unsigned long)s_telem.xruns,
                                  (unsigned)s_telem.midi_connected,
                                  (unsigned)s_telem.disp_physical,
                                  s_telem.midi_device);
                if (tn > 0) {
                    httpd_ws_frame_t tf = { .final = true, .type = HTTPD_WS_TYPE_TEXT, .payload = (uint8_t *)tbuf, .len = (size_t)tn };
                    httpd_ws_send_frame(req, &tf);
                }
                xSemaphoreGive(s_ws_tx_mux);
            }
            notify_p4_client_count();
            sdio_send_frame(P4_LINK_MSG_PING, NULL, 0);
        } else if (msg_type == P4_LINK_MSG_CTRL_SET && pkt.len >= 7) {
            p4_link_ctrl_set_t cs = {0};
            memcpy(&cs.ctrl_id, &buf[1], 2);
            memcpy(&cs.value, &buf[3], 4);
            sdio_send_frame(P4_LINK_MSG_CTRL_SET, &cs, sizeof(cs));
        } else if (msg_type == P4_LINK_MSG_KEY_EVENT && pkt.len >= 9) {
            p4_link_key_event_t ke = {0};
            ke.type = buf[1];
            ke.channel = buf[2];
            memcpy(&ke.id, &buf[3], 2);
            memcpy(&ke.value, &buf[5], 4);
            sdio_send_frame(P4_LINK_MSG_KEY_EVENT, &ke, sizeof(ke));
        } else if (msg_type == P4_LINK_MSG_TOUCH_EVENT && pkt.len >= 9) {
            p4_link_touch_event_t te = {0};
            te.pointer_id = buf[1];
            te.pressed = buf[2];
            memcpy(&te.x, &buf[3], 2);
            memcpy(&te.y, &buf[5], 2);
            memcpy(&te.pressure, &buf[7], 2);
            sdio_send_frame(P4_LINK_MSG_TOUCH_EVENT, &te, sizeof(te));
        }
    }
    return ESP_OK;
}

static esp_err_t wifi_post_handler(httpd_req_t *req)
{
    char body[256] = {0};
    int len = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    if (httpd_req_recv(req, body, len) > 0) {
        char ssid[33] = {0}, pass[65] = {0};
        if (json_get_str(body, "ssid", ssid, sizeof(ssid)) && ssid[0] != '\0') {
            json_get_str(body, "pass", pass, sizeof(pass));
            nvs_handle_t nvs;
            if (nvs_open("wifi_cfg", NVS_READWRITE, &nvs) == ESP_OK) {
                nvs_set_str(nvs, "ssid", ssid);
                nvs_set_str(nvs, "pass", pass);
                nvs_commit(nvs);
                nvs_close(nvs);
            }
        }
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"rebooting\":true}", HTTPD_RESP_USE_STRLEN);
    xTaskCreate(delayed_reboot_task, "reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static esp_err_t ota_c6_post_handler(httpd_req_t *req)
{
    if (req->content_len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Empty body");
        return ESP_FAIL;
    }
    const esp_partition_t *part = esp_ota_get_next_update_partition(NULL);
    if (!part) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition");
        return ESP_FAIL;
    }
    esp_ota_handle_t ota = 0;
    if (esp_ota_begin(part, (size_t)req->content_len, &ota) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "esp_ota_begin failed");
        return ESP_FAIL;
    }

    uint8_t buf[1024];
    int rem = req->content_len;
    while (rem > 0) {
        int r = httpd_req_recv(req, (char *)buf, rem < (int)sizeof(buf) ? rem : (int)sizeof(buf));
        if (r <= 0) {
            if (r == HTTPD_SOCK_ERR_TIMEOUT) continue;
            esp_ota_abort(ota);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Recv failed");
            return ESP_FAIL;
        }
        if (esp_ota_write(ota, buf, (size_t)r) != ESP_OK) {
            esp_ota_abort(ota);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Write failed");
            return ESP_FAIL;
        }
        rem -= r;
    }

    if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(part) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA verify failed");
        return ESP_FAIL;
    }
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"rebooting\":true}", HTTPD_RESP_USE_STRLEN);
    xTaskCreate(delayed_reboot_task, "ota_reboot", 2048, NULL, 5, NULL);
    return ESP_OK;
}

static esp_err_t slots_get_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, s_slots_json, (ssize_t)s_slots_len);
    return ESP_OK;
}

static esp_err_t slots_switch_post_handler(httpd_req_t *req)
{
    char body[64] = {0};
    int len = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    if (len <= 0 || httpd_req_recv(req, body, len) <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing slot");
        return ESP_FAIL;
    }
    int slot = -1;
    const char *p = strstr(body, "\"slot\"");
    if (p) {
        p = strchr(p, ':');
        if (p) slot = atoi(p + 1);
    }
    if (slot < 0 || slot > 2) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid slot (0..2)");
        return ESP_FAIL;
    }
    uint8_t s = (uint8_t)slot;
    sdio_send_frame(P4_LINK_MSG_SLOT_SWITCH, &s, 1);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"switching\":true}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t reboot_p4_post_handler(httpd_req_t *req)
{
    uint8_t cmd = 0xFF;
    sdio_send_frame(P4_LINK_MSG_SLOT_SWITCH, &cmd, 1);
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"rebooting\":true}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t sd_fw_get_handler(httpd_req_t *req)
{
    if (!s_sd_fw_sem) s_sd_fw_sem = xSemaphoreCreateBinary();
    xSemaphoreTake(s_sd_fw_sem, 0);
    sdio_send_frame(P4_LINK_MSG_SD_FW_REQ, NULL, 0);
    xSemaphoreTake(s_sd_fw_sem, pdMS_TO_TICKS(1500));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, s_sd_fw_json, (ssize_t)s_sd_fw_len);
    return ESP_OK;
}

static esp_err_t sd_fw_boot_post_handler(httpd_req_t *req)
{
    char body[128] = {0};
    int len = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    if (len <= 0 || httpd_req_recv(req, body, len) <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing file");
        return ESP_FAIL;
    }
    char fname[48] = {0};
    const char *p = strstr(body, "\"file\"");
    if (p) {
        p = strchr(p + 6, '"');
        if (p) {
            p++;
            const char *end = strchr(p, '"');
            if (end && end > p) {
                size_t flen = (size_t)(end - p);
                if (flen >= sizeof(fname)) flen = sizeof(fname) - 1;
                memcpy(fname, p, flen);
                fname[flen] = '\0';
            }
        }
    }
    if (fname[0] == '\0' || strstr(fname, "..") || strchr(fname, '/')) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware filename");
        return ESP_FAIL;
    }
    sdio_send_frame(P4_LINK_MSG_SD_FW_BOOT, fname, (uint16_t)strlen(fname));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"loading\":true}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t sd_fw_delete_post_handler(httpd_req_t *req)
{
    char body[128] = {0};
    int len = req->content_len < (int)sizeof(body) - 1 ? req->content_len : (int)sizeof(body) - 1;
    if (len <= 0 || httpd_req_recv(req, body, len) <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing file");
        return ESP_FAIL;
    }
    char fname[48] = {0};
    const char *p = strstr(body, "\"file\"");
    if (p) {
        p = strchr(p + 6, '"');
        if (p) {
            p++;
            const char *end = strchr(p, '"');
            if (end && end > p) {
                size_t flen = (size_t)(end - p);
                if (flen >= sizeof(fname)) flen = sizeof(fname) - 1;
                memcpy(fname, p, flen);
                fname[flen] = '\0';
            }
        }
    }
    if (fname[0] == '\0' || strstr(fname, "..") || strchr(fname, '/')) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid firmware filename");
        return ESP_FAIL;
    }
    if (!s_sd_fw_sem) s_sd_fw_sem = xSemaphoreCreateBinary();
    xSemaphoreTake(s_sd_fw_sem, 0);
    sdio_send_frame(P4_LINK_MSG_SD_FW_DEL, fname, (uint16_t)strlen(fname));
    xSemaphoreTake(s_sd_fw_sem, pdMS_TO_TICKS(1500));
    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, s_sd_fw_json, (ssize_t)s_sd_fw_len);
    return ESP_OK;
}

#define P4_OTA_CHUNK_SIZE 3840 /* Fits inside 4096-byte SDIO DMA buffer (~2x fewer roundtrips) */

static bool p4_ota_send_and_wait_type(p4_link_msg_type_t msg_type, uint8_t cmd, uint8_t slot, uint16_t seq,
                                      uint32_t total_size, const void *data, size_t len)
{
    static uint8_t pkt[sizeof(p4_link_ota_hdr_t) + P4_OTA_CHUNK_SIZE];
    if (len > P4_OTA_CHUNK_SIZE) return false;
    p4_link_ota_hdr_t oh = { .cmd = cmd, .slot = slot, .seq = seq, .total_size = total_size };
    memcpy(pkt, &oh, sizeof(oh));
    if (data && len > 0) memcpy(pkt + sizeof(oh), data, len);

    /* Clear any stale semaphore token */
    xSemaphoreTake(s_p4_ota_ack_sem, 0);
    sdio_send_frame(msg_type, pkt, (uint16_t)(sizeof(oh) + len));
    if (xSemaphoreTake(s_p4_ota_ack_sem, pdMS_TO_TICKS(15000)) != pdTRUE) {
        return false;
    }
    return (s_p4_ota_ack_seq == seq && s_p4_ota_ack_status == 0);
}

static bool p4_ota_send_and_wait(uint8_t cmd, uint8_t slot, uint16_t seq,
                                 uint32_t total_size, const void *data, size_t len)
{
    return p4_ota_send_and_wait_type(P4_LINK_MSG_P4_OTA, cmd, slot, seq, total_size, data, len);
}

static int recv_full_chunk(httpd_req_t *req, uint8_t *buf, int target_len)
{
    int got = 0;
    int timeouts = 0;
    while (got < target_len) {
        int r = httpd_req_recv(req, (char *)(buf + got), target_len - got);
        if (r > 0) {
            got += r;
            timeouts = 0;
        } else if (r == HTTPD_SOCK_ERR_TIMEOUT) {
            if (++timeouts >= 6) return -1;
            continue;
        } else {
            return -1;
        }
    }
    return got;
}

static esp_err_t sd_fw_upload_post_handler(httpd_req_t *req)
{
    if (req->content_len <= 288 || req->content_len > 2 * 1024 * 1024) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid P4 binary size for sd_slot");
        return ESP_FAIL;
    }
    if (!s_p4_ota_ack_sem) {
        s_p4_ota_ack_sem = xSemaphoreCreateBinary();
    }
    char query[96] = {0};
    char fname[48] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        httpd_query_key_value(query, "file", fname, sizeof(fname));
    }
    if (fname[0] == '\0' || strstr(fname, "..") || strchr(fname, '/')) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing or invalid ?file=name.bin");
        return ESP_FAIL;
    }

    esp_wifi_set_ps(WIFI_PS_NONE);

    uint16_t seq = 1;
    if (!p4_ota_send_and_wait_type(P4_LINK_MSG_SD_FW_UPLOAD, P4_OTA_CMD_BEGIN, 0, seq++,
                                   (uint32_t)req->content_len, fname, strlen(fname))) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "SD upload begin failed (check SD card)");
        return ESP_FAIL;
    }

    static uint8_t rxbuf[P4_OTA_CHUNK_SIZE];
    int rem = req->content_len;
    while (rem > 0) {
        int to_read = rem > (int)sizeof(rxbuf) ? (int)sizeof(rxbuf) : rem;
        int r = recv_full_chunk(req, rxbuf, to_read);
        if (r <= 0) {
            p4_ota_send_and_wait_type(P4_LINK_MSG_SD_FW_UPLOAD, P4_OTA_CMD_ABORT, 0, seq++, 0, NULL, 0);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "HTTP recv failed");
            return ESP_FAIL;
        }
        if (!p4_ota_send_and_wait_type(P4_LINK_MSG_SD_FW_UPLOAD, P4_OTA_CMD_DATA, 0, seq++, 0, rxbuf, (size_t)r)) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "SD write failed");
            return ESP_FAIL;
        }
        rem -= r;
    }

    if (!p4_ota_send_and_wait_type(P4_LINK_MSG_SD_FW_UPLOAD, P4_OTA_CMD_END_NO_BOOT, 0, seq++, 0, NULL, 0)) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Uploaded .bin is not a valid ESP32-P4 firmware");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"saved\":true}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t ota_p4_post_handler(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > 3 * 1024 * 1024) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid P4 binary size");
        return ESP_FAIL;
    }
    if (!s_p4_ota_ack_sem) {
        s_p4_ota_ack_sem = xSemaphoreCreateBinary();
    }
    uint8_t slot = 1;
    bool boot_now = true;
    char query[64] = {0};
    if (httpd_req_get_url_query_str(req, query, sizeof(query)) == ESP_OK) {
        char val[16] = {0};
        if (httpd_query_key_value(query, "slot", val, sizeof(val)) == ESP_OK) {
            int s = atoi(val);
            if (s >= 0 && s <= 2) slot = (uint8_t)s;
        }
        if (httpd_query_key_value(query, "boot", val, sizeof(val)) == ESP_OK) {
            boot_now = (atoi(val) != 0);
        }
    }

    esp_wifi_set_ps(WIFI_PS_NONE);

    uint16_t seq = 1;
    if (!p4_ota_send_and_wait(P4_OTA_CMD_BEGIN, slot, seq++, (uint32_t)req->content_len, NULL, 0)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "P4 OTA begin failed");
        return ESP_FAIL;
    }

    static uint8_t rxbuf[P4_OTA_CHUNK_SIZE];
    int rem = req->content_len;
    while (rem > 0) {
        int to_read = rem > (int)sizeof(rxbuf) ? (int)sizeof(rxbuf) : rem;
        int r = recv_full_chunk(req, rxbuf, to_read);
        if (r <= 0) {
            p4_ota_send_and_wait(P4_OTA_CMD_ABORT, slot, seq++, 0, NULL, 0);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "HTTP recv failed");
            return ESP_FAIL;
        }
        if (!p4_ota_send_and_wait(P4_OTA_CMD_DATA, slot, seq++, 0, rxbuf, (size_t)r)) {
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "P4 OTA write failed");
            return ESP_FAIL;
        }
        rem -= r;
    }

    uint8_t end_cmd = boot_now ? P4_OTA_CMD_END_BOOT : P4_OTA_CMD_END_NO_BOOT;
    if (!p4_ota_send_and_wait(end_cmd, slot, seq++, 0, NULL, 0)) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "P4 OTA end failed");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json");
    httpd_resp_send(req, "{\"ok\":true,\"flashed\":true}", HTTPD_RESP_USE_STRLEN);
    return ESP_OK;
}

static esp_err_t captive_redirect_handler(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_status(req, "302 Temporary Redirect");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_send(req, NULL, 0);
    return ESP_OK;
}

static void udp_net_midi_task(void *arg)
{
    (void)arg;
    int sock_osc = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    int sock_rtp = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    struct sockaddr_in addr = { 0 };
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    if (sock_osc >= 0) {
        addr.sin_port = htons(9000);
        if (bind(sock_osc, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            close(sock_osc);
            sock_osc = -1;
        } else {
            ESP_LOGI(TAG, "UDP OSC listener active on port 9000");
        }
    }
    if (sock_rtp >= 0) {
        addr.sin_port = htons(5004);
        if (bind(sock_rtp, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
            close(sock_rtp);
            sock_rtp = -1;
        } else {
            ESP_LOGI(TAG, "UDP RTP-MIDI listener active on port 5004");
        }
    }

    uint8_t pkt[2 + 240];
    while (sock_osc >= 0 || sock_rtp >= 0) {
        fd_set rfds;
        FD_ZERO(&rfds);
        int maxfd = -1;
        if (sock_osc >= 0) { FD_SET(sock_osc, &rfds); if (sock_osc > maxfd) maxfd = sock_osc; }
        if (sock_rtp >= 0) { FD_SET(sock_rtp, &rfds); if (sock_rtp > maxfd) maxfd = sock_rtp; }
        struct timeval tv = { .tv_sec = 0, .tv_usec = 200000 };
        if (select(maxfd + 1, &rfds, NULL, NULL, &tv) <= 0) continue;

        if (sock_osc >= 0 && FD_ISSET(sock_osc, &rfds)) {
            int n = recvfrom(sock_osc, pkt + 2, sizeof(pkt) - 2, 0, NULL, NULL);
            if (n > 0) {
                pkt[0] = P4_NET_MIDI_PROTO_OSC;
                pkt[1] = 0;
                sdio_send_frame(P4_LINK_MSG_NET_MIDI, pkt, (uint16_t)(n + 2));
            }
        }
        if (sock_rtp >= 0 && FD_ISSET(sock_rtp, &rfds)) {
            struct sockaddr_in peer = { 0 };
            socklen_t plen = sizeof(peer);
            int n = recvfrom(sock_rtp, pkt + 2, sizeof(pkt) - 2, 0, (struct sockaddr *)&peer, &plen);
            if (n >= 12) {
                /* Auto-accept AppleMIDI (0xFFFF 'IN') session invitations on port 5004 */
                if (pkt[2] == 0xFF && pkt[3] == 0xFF && pkt[4] == 'I' && pkt[5] == 'N' && n >= 16) {
                    uint8_t reply[32];
                    memcpy(reply, pkt + 2, 16);
                    reply[2] = 'O'; reply[3] = 'K';
                    const char *name = "P4-1-Synth";
                    size_t nlen = strlen(name) + 1;
                    memcpy(reply + 16, name, nlen);
                    sendto(sock_rtp, reply, 16 + nlen, 0, (struct sockaddr *)&peer, plen);
                } else if ((pkt[2] & 0xC0) == 0x80 && n > 12) {
                    /* Standard RTP-MIDI packet: strip 12-byte RTP header & forward MIDI command section */
                    size_t midi_len = (size_t)(n - 12);
                    memmove(pkt + 2, pkt + 14, midi_len);
                    pkt[0] = P4_NET_MIDI_PROTO_RTP;
                    pkt[1] = 0;
                    sdio_send_frame(P4_LINK_MSG_NET_MIDI, pkt, (uint16_t)(midi_len + 2));
                }
            }
        }
    }
    vTaskDelete(NULL);
}

static void start_http_server(void)
{
    if (!s_ws_tx_mux) {
        s_ws_tx_mux = xSemaphoreCreateMutex();
    }
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 16;
    cfg.stack_size = 6144;
    cfg.recv_wait_timeout = 15;
    cfg.send_wait_timeout = 15;
    ESP_ERROR_CHECK(httpd_start(&s_httpd, &cfg));

    static const httpd_uri_t u_idx    = { .uri = "/",                 .method = HTTP_GET,  .handler = index_get_handler };
    static const httpd_uri_t u_stat   = { .uri = "/api/status",       .method = HTTP_GET,  .handler = status_get_handler };
    static const httpd_uri_t u_ws     = { .uri = "/ws",               .method = HTTP_GET,  .handler = ws_handler, .is_websocket = true };
    static const httpd_uri_t u_wifi   = { .uri = "/api/wifi",         .method = HTTP_POST, .handler = wifi_post_handler };
    static const httpd_uri_t u_ota    = { .uri = "/api/ota/c6",       .method = HTTP_POST, .handler = ota_c6_post_handler };
    static const httpd_uri_t u_slots  = { .uri = "/api/slots",        .method = HTTP_GET,  .handler = slots_get_handler };
    static const httpd_uri_t u_sw     = { .uri = "/api/slots/switch", .method = HTTP_POST, .handler = slots_switch_post_handler };
    static const httpd_uri_t u_reboot = { .uri = "/api/reboot",       .method = HTTP_POST, .handler = reboot_p4_post_handler };
    static const httpd_uri_t u_otap4  = { .uri = "/api/ota/p4",       .method = HTTP_POST, .handler = ota_p4_post_handler };
    static const httpd_uri_t u_sdfw   = { .uri = "/api/sd/firmwares", .method = HTTP_GET,  .handler = sd_fw_get_handler };
    static const httpd_uri_t u_sdboot = { .uri = "/api/sd/boot",      .method = HTTP_POST, .handler = sd_fw_boot_post_handler };
    static const httpd_uri_t u_sdup   = { .uri = "/api/sd/upload",    .method = HTTP_POST, .handler = sd_fw_upload_post_handler };
    static const httpd_uri_t u_sddel  = { .uri = "/api/sd/delete",    .method = HTTP_POST, .handler = sd_fw_delete_post_handler };

    httpd_register_uri_handler(s_httpd, &u_idx);
    httpd_register_uri_handler(s_httpd, &u_stat);
    httpd_register_uri_handler(s_httpd, &u_ws);
    httpd_register_uri_handler(s_httpd, &u_wifi);
    httpd_register_uri_handler(s_httpd, &u_ota);
    httpd_register_uri_handler(s_httpd, &u_slots);
    httpd_register_uri_handler(s_httpd, &u_sw);
    httpd_register_uri_handler(s_httpd, &u_reboot);
    httpd_register_uri_handler(s_httpd, &u_otap4);
    httpd_register_uri_handler(s_httpd, &u_sdfw);
    httpd_register_uri_handler(s_httpd, &u_sdboot);
    httpd_register_uri_handler(s_httpd, &u_sdup);
    httpd_register_uri_handler(s_httpd, &u_sddel);
    httpd_register_err_handler(s_httpd, HTTPD_404_NOT_FOUND, captive_redirect_handler);
    xTaskCreate(udp_net_midi_task, "udp_midi", 3072, NULL, 5, NULL);
}

void app_main(void)
{
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ESP_ERROR_CHECK(nvs_flash_init());
    }

    init_sdio_slave();
    init_wifi();
    start_http_server();

    /* Only cancel OTA rollback AFTER SDIO, Wi-Fi, and HTTP server are all up */
    esp_ota_mark_app_valid_cancel_rollback();
    ESP_LOGI(TAG, "P4-1 Synth ESP32-C6 Web UI, Virtual Display & OTA Server ready!");
}
