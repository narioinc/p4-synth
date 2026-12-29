#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) onboard 4-bit SDIO pins (P4 <-> C6) */
#define P4_PIN_SDIO_CLK     18
#define P4_PIN_SDIO_CMD     19
#define P4_PIN_SDIO_D0      14
#define P4_PIN_SDIO_D1      15
#define P4_PIN_SDIO_D2      16
#define P4_PIN_SDIO_D3      17
#define P4_PIN_C6_RESET     54

/* 2048-byte SDIO DMA buffer gives ~2036 bytes payload per packet (~4 full 240px RGB565 scanlines!) */
#define P4_SDIO_BUF_SIZE    4096
#define P4_LINK_MAGIC0      0x50  /* 'P' */
#define P4_LINK_MAGIC1      0x34  /* '4' */

typedef enum {
    P4_LINK_MSG_TELEMETRY = 0x01, /* P4 -> C6: p4_link_telemetry_t */
    P4_LINK_MSG_FB_RECT   = 0x02, /* P4 -> C6: p4_link_fb_rect_hdr_t + RGB565 pixels */
    P4_LINK_MSG_SCHEMA    = 0x03, /* P4 -> C6: UTF-8 JSON control schema */
    P4_LINK_MSG_CTRL_SET  = 0x04, /* Bidirectional: p4_link_ctrl_set_t */
    P4_LINK_MSG_KEY_EVENT = 0x05, /* C6 -> P4: p4_link_key_event_t */
    P4_LINK_MSG_LED_STATE = 0x06, /* P4 -> C6: raw LED brightness bytes */
    P4_LINK_MSG_PING      = 0x07, /* Bidirectional heartbeat / schema request */
    P4_LINK_MSG_LOG       = 0x08, /* C6 -> P4: short UTF-8 status/log line */
    P4_LINK_MSG_SET_WIFI  = 0x09, /* P4 -> C6: p4_link_set_wifi_t (saves NVS + reconnects) */
    P4_LINK_MSG_TOUCH_EVENT = 0x0A, /* C6 -> P4: p4_link_touch_event_t (Virtual Display touch) */
    P4_LINK_MSG_SLOT_LIST   = 0x0B, /* P4 -> C6: JSON list of installed OTA synth slots */
    P4_LINK_MSG_SLOT_SWITCH = 0x0C, /* C6 -> P4: uint8_t target slot_idx (0..2) */
    P4_LINK_MSG_P4_OTA      = 0x0D, /* C6 -> P4: p4_link_ota_hdr_t + firmware chunk */
    P4_LINK_MSG_P4_OTA_ACK  = 0x0E, /* P4 -> C6: p4_link_ota_ack_t per-chunk flow control */
    P4_LINK_MSG_CTRL_BATCH  = 0x0F, /* P4 -> C6: p4_link_ctrl_batch_hdr_t + N * p4_link_ctrl_item_t */
    P4_LINK_MSG_CLIENT_STATE= 0x10, /* C6 -> P4: uint8_t ws_client_count (0 = pause virtual FB) */
    P4_LINK_MSG_NET_MIDI    = 0x11, /* C6 -> P4: p4_link_net_midi_hdr_t + raw OSC / RTP-MIDI / BLE-MIDI */
    P4_LINK_MSG_SD_FW_LIST  = 0x12, /* P4 -> C6: UTF-8 JSON list of .bin files in /sdcard/firmwares */
    P4_LINK_MSG_SD_FW_REQ   = 0x13, /* C6 -> P4: empty payload requesting fresh SD firmware scan */
    P4_LINK_MSG_SD_FW_BOOT  = 0x14, /* C6 -> P4: filename string inside /sdcard/firmwares to boot via sd_slot */
    P4_LINK_MSG_SD_FW_UPLOAD= 0x15, /* C6 -> P4: p4_link_ota_hdr_t + filename (BEGIN) or chunk (DATA) to save to SD */
    P4_LINK_MSG_SD_FW_DEL   = 0x16, /* C6 -> P4: filename string inside /sdcard/firmwares to delete */
} p4_link_msg_type_t;

#define P4_FB_FLAG_FRAME_END     0x01  /* Set in p4_link_fb_rect_hdr_t.reserved on final stripe of frame */
#define P4_LINK_FLAG_CHUNK_CONT  0x01  /* Set in p4_link_hdr_t.flags: continuation chunk (append) */
#define P4_LINK_FLAG_CHUNK_MORE  0x02  /* Set in p4_link_hdr_t.flags: more chunks follow */

typedef struct __attribute__((packed)) {
    uint8_t  magic0;
    uint8_t  magic1;
    uint8_t  type;
    uint8_t  flags;
    uint16_t len;
} p4_link_hdr_t;

typedef struct __attribute__((packed)) {
    float    cpu_load_pct;
    float    cpu_peak_pct;
    float    peak_l;
    float    peak_r;
    uint32_t xruns;
    uint32_t sample_rate;
    uint16_t block_frames;
    uint16_t fb_width;
    uint16_t fb_height;
    uint8_t  midi_connected;
    uint8_t  disp_physical;  /* 1 = physical display active (WS virtual display stopped), 0 = virtual */
    uint32_t midi_rx_packets;
    char     midi_device[48];
} p4_link_telemetry_t;

typedef struct __attribute__((packed)) {
    uint16_t x;
    uint16_t y;
    uint16_t w;
    uint16_t h;
    uint8_t  encoding; /* 0 = RAW RGB565 LE */
    uint8_t  reserved;
} p4_link_fb_rect_hdr_t;

typedef struct __attribute__((packed)) {
    uint16_t ctrl_id;
    uint16_t reserved;
    float    value;
} p4_link_ctrl_set_t;

typedef struct __attribute__((packed)) {
    uint16_t ctrl_id;
    float    value;
} p4_link_ctrl_item_t;

typedef struct __attribute__((packed)) {
    uint16_t count;
    uint16_t reserved;
} p4_link_ctrl_batch_hdr_t;

typedef struct __attribute__((packed)) {
    uint8_t  type;     /* 1 = NOTE_ON, 2 = NOTE_OFF, 3 = CC, 4 = PITCH_BEND */
    uint8_t  channel;
    uint16_t id;
    float    value;
} p4_link_key_event_t;

typedef struct __attribute__((packed)) {
    char ssid[33];
    char pass[65];
} p4_link_set_wifi_t;

typedef struct __attribute__((packed)) {
    uint8_t  pointer_id;
    uint8_t  pressed;  /* 1 = down/move, 0 = up */
    int16_t  x;
    int16_t  y;
    uint16_t pressure; /* 0..4095 */
} p4_link_touch_event_t;

typedef enum {
    P4_OTA_CMD_BEGIN        = 1,
    P4_OTA_CMD_DATA         = 2,
    P4_OTA_CMD_END_BOOT     = 3,
    P4_OTA_CMD_END_NO_BOOT  = 4,
    P4_OTA_CMD_ABORT        = 5,
} p4_link_ota_cmd_t;

typedef struct __attribute__((packed)) {
    uint8_t  cmd;
    uint8_t  slot;
    uint16_t seq;
    uint32_t total_size;
} p4_link_ota_hdr_t;

typedef enum {
    P4_NET_MIDI_PROTO_OSC = 1,
    P4_NET_MIDI_PROTO_RTP = 2,
    P4_NET_MIDI_PROTO_BLE = 3,
} p4_net_midi_proto_t;

typedef struct __attribute__((packed)) {
    uint8_t proto;    /* p4_net_midi_proto_t */
    uint8_t reserved;
} p4_link_net_midi_hdr_t;

typedef struct __attribute__((packed)) {
    uint16_t seq;
    int16_t  status; /* 0 = ESP_OK, <0 = error */
} p4_link_ota_ack_t;

#ifdef __cplusplus
}
#endif
