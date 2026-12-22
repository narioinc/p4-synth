#include "p4synth/p4_net_midi.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_controls.h"

#include <stdlib.h>
#include <string.h>

static p4_osc_cb_t s_osc_cb = NULL;
static void       *s_osc_ctx = NULL;

void p4_net_midi_set_osc_cb(p4_osc_cb_t cb, void *user_ctx)
{
    s_osc_cb = cb;
    s_osc_ctx = user_ctx;
}

static uint32_t read_be32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static size_t pad4(size_t n) { return (n + 4u) & ~3u; }

bool p4_net_midi_parse_osc(const uint8_t *pkt, size_t len)
{
    if (!pkt || len < 8 || pkt[0] != '/') return false;

    /* 1. Null-terminated OSC address padded to 4-byte boundary */
    size_t addr_len = 0;
    while (addr_len < len && pkt[addr_len] != '\0') addr_len++;
    if (addr_len >= len) return false;
    const char *addr = (const char *)pkt;
    size_t pos = pad4(addr_len);
    if (pos >= len || pkt[pos] != ',') return false;

    /* 2. Type tag string (e.g. ",f" or ",i") */
    size_t tag_start = pos;
    while (pos < len && pkt[pos] != '\0') pos++;
    if (pos >= len) return false;
    char tag1 = (pos > tag_start + 1) ? (char)pkt[tag_start + 1] : '\0';
    size_t arg_pos = pad4(pos);
    if (arg_pos + 4 > len) return false;

    float val = 0.0f;
    if (tag1 == 'f') {
        uint32_t bits = read_be32(&pkt[arg_pos]);
        memcpy(&val, &bits, sizeof(float));
    } else if (tag1 == 'i') {
        val = (float)(int32_t)read_be32(&pkt[arg_pos]);
    } else {
        return false;
    }

    /* 3. Built-in P4-Synth OSC routes */
    if (strncmp(addr, "/p4/ctrl/", 9) == 0) {
        uint16_t cid = (uint16_t)atoi(addr + 9);
        p4_ctrl_set_value(cid, val, P4_CTRL_SRC_WEBUI);
        return true;
    }
    if (strncmp(addr, "/p4/note/", 9) == 0) {
        uint8_t note = (uint8_t)(atoi(addr + 9) & 0x7F);
        p4_event_t ev = {
            .type = (val > 0.001f) ? P4_EVT_NOTE_ON : P4_EVT_NOTE_OFF,
            .channel = 0,
            .id = note,
            .value = (val > 1.0f) ? (val / 127.0f) : val,
        };
        p4_audio_post_event(&ev);
        return true;
    }
    if (s_osc_cb) {
        s_osc_cb(addr, val, s_osc_ctx);
    }
    return true;
}

static size_t decode_midi_stream(const uint8_t *buf, size_t len, bool ble_timestamps)
{
    if (!buf || len < 2) return 0;
    size_t pos = ble_timestamps ? 1u : 0u; /* BLE-MIDI starts with 1-byte header (bit7=1) */
    uint8_t running_status = 0;
    size_t decoded = 0;

    while (pos < len) {
        if (ble_timestamps && (buf[pos] & 0x80u)) {
            /* Timestamp low byte precedes each BLE-MIDI message */
            pos++;
            if (pos >= len) break;
        }
        uint8_t b = buf[pos];
        if (b & 0x80u) {
            running_status = b;
            pos++;
        }
        uint8_t type = running_status & 0xF0u;
        uint8_t ch   = running_status & 0x0Fu;

        if ((type == 0x80u || type == 0x90u || type == 0xB0u || type == 0xE0u) && pos + 2 <= len) {
            uint8_t d1 = buf[pos++];
            uint8_t d2 = buf[pos++];
            p4_event_t ev = { .channel = ch };
            if (type == 0x80u || (type == 0x90u && d2 == 0)) {
                ev.type = P4_EVT_NOTE_OFF; ev.id = d1 & 0x7F; ev.value = 0.0f;
            } else if (type == 0x90u) {
                ev.type = P4_EVT_NOTE_ON; ev.id = d1 & 0x7F; ev.value = (float)(d2 & 0x7F) / 127.0f;
            } else if (type == 0xB0u) {
                ev.type = P4_EVT_CC; ev.id = d1 & 0x7F; ev.value = (float)(d2 & 0x7F) / 127.0f;
                p4_controls_handle_midi_cc((uint8_t)ev.id, ev.value);
            } else {
                int v14 = ((int)(d2 & 0x7F) << 7) | (int)(d1 & 0x7F);
                ev.type = P4_EVT_PITCH_BEND; ev.value = (float)(v14 - 8192) / 8192.0f;
            }
            p4_audio_post_event(&ev);
            decoded++;
        } else {
            pos++;
        }
    }
    return decoded;
}

size_t p4_net_midi_parse_ble(const uint8_t *pkt, size_t len)
{
    if (!pkt || len < 3 || (pkt[0] & 0x80u) == 0) return 0;
    return decode_midi_stream(pkt, len, true);
}

size_t p4_net_midi_parse_rtp(const uint8_t *pkt, size_t len)
{
    if (!pkt || len < 14) return 0;
    /* Skip 12-byte RTP header + 1-byte (or 2-byte) RFC 6295 MIDI command header */
    size_t hdr = 12u + ((pkt[12] & 0x80u) ? 2u : 1u);
    if (hdr >= len) return 0;
    return decode_midi_stream(pkt + hdr, len - hdr, false);
}
