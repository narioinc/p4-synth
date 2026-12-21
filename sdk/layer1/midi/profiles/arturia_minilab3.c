#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"
#include <string.h>

/* ============================================================================
 * Arturia MiniLab 3 (VID=0x1C75, PID=0x020A)
 *   - 8 Rotary Encoders:  CC 74, 71, 76, 77, 93, 18, 19, 16 -> KNOB (0..7)
 *   - 4 Faders:           CC 82, 83, 85, 17                 -> KNOB (8..11)
 *   - 8 Pads x 2 Banks:   Ch 10 (index 9), Notes 36..51     -> PAD_DOWN / PAD_UP (0..15)
 *   - Shift Transport:    CC 105=STOP, 106=PLAY, 107=REC, 108=LOOP, 109=QUANTIZE
 *   - RGB Pad LEDs:       Arturia SysEx (F0 00 20 6B 7F 42 02 02 16 <id> <r7> <g7> <b7> F7)
 *   - 2-Line OLED Screen: Arturia SysEx (F0 00 20 6B 7F 42 04 02 60 1F 07 01 <l1> 00 02 <l2> 00 F7)
 * ============================================================================ */

static int minilab3_knob_index(uint16_t cc)
{
    static const uint8_t k_cc_map[12] = {
        74, 71, 76, 77, 93, 18, 19, 16, /* Encoders 1..8 */
        82, 83, 85, 17                  /* Faders 1..4   */
    };
    for (int i = 0; i < 12; i++) {
        if (k_cc_map[i] == cc) return i;
    }
    return -1;
}

static bool arturia_minilab3_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC) {
        int idx = minilab3_knob_index(in_ev->id);
        if (idx >= 0) {
            out_ev->type = P4_SURF_EVT_KNOB;
            out_ev->index = (uint8_t)idx;
            out_ev->value = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
        if (in_ev->id >= 105 && in_ev->id <= 109 && in_ev->value > 0.5f) {
            static const uint8_t map[5] = { 1, 0, 2, 4, 3 }; /* STOP, PLAY, REC, LOOP, QUANT */
            out_ev->type = P4_SURF_EVT_TRANSPORT;
            out_ev->index = map[in_ev->id - 105];
            out_ev->value = 1.0f;
            out_ev->is_relative = false;
            return true;
        }
    } else if ((in_ev->type == P4_EVT_NOTE_ON || in_ev->type == P4_EVT_NOTE_OFF) &&
               in_ev->channel == 9 && in_ev->id >= 36 && in_ev->id <= 51) {
        out_ev->type = (in_ev->type == P4_EVT_NOTE_ON) ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
        out_ev->index = (uint8_t)(in_ev->id - 36);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }
    return false;
}

static esp_err_t arturia_minilab3_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* Arturia MiniLab 3 pad LED IDs: Bank A = 0x34..0x3B, Bank B = 0x3C..0x43 */
    uint8_t led_id = (uint8_t)(0x34 + pad_idx);
    uint8_t sysex[14] = {
        0xF0, 0x00, 0x20, 0x6B, 0x7F, 0x42,
        0x02, 0x02, 0x16, led_id,
        (uint8_t)(r >> 1), (uint8_t)(g >> 1), (uint8_t)(b >> 1),
        0xF7
    };
    return p4_usb_midi_send_sysex(sysex, sizeof(sysex));
}

static esp_err_t arturia_minilab3_set_oled_text(const char *line1, const char *line2)
{
    /* Arturia MiniLab 3 2-line OLED SysEx payload (max 16 chars per line, 7-bit ASCII) */
    uint8_t sysex[64];
    size_t pos = 0;
    static const uint8_t k_hdr[12] = {
        0xF0, 0x00, 0x20, 0x6B, 0x7F, 0x42,
        0x04, 0x02, 0x60, 0x1F, 0x07, 0x01
    };
    memcpy(sysex, k_hdr, sizeof(k_hdr));
    pos = sizeof(k_hdr);

    if (line1) {
        for (size_t i = 0; i < 16 && line1[i] != '\0'; i++) {
            sysex[pos++] = (uint8_t)(line1[i] & 0x7F);
        }
    }
    sysex[pos++] = 0x00;
    sysex[pos++] = 0x02;

    if (line2) {
        for (size_t i = 0; i < 16 && line2[i] != '\0'; i++) {
            sysex[pos++] = (uint8_t)(line2[i] & 0x7F);
        }
    }
    sysex[pos++] = 0x00;
    sysex[pos++] = 0xF7;
    return p4_usb_midi_send_sysex(sysex, pos);
}

const p4_midi_profile_t p4_profile_arturia_minilab3 = {
    .name = "Arturia MiniLab 3",
    .vid = 0x1C75,
    .pid = 0x020A,
    .translate = arturia_minilab3_translate,
    .set_pad_rgb = arturia_minilab3_set_pad_rgb,
    .set_oled_text = arturia_minilab3_set_oled_text,
};
