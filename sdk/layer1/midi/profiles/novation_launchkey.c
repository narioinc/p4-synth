#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"

/* ============================================================================
 * Novation Launchkey Family (VID=0x1235)
 *   - Launchkey Mini Mk3:    PID=0x0102
 *   - Launchkey Mini 25 Mk4: PID=0x0142
 *   - Launchkey 25 Mk3:      PID=0x0134
 *
 * Mapping:
 *   - 8 Rotary Pots:         CC 21..28 -> P4_SURF_EVT_KNOB (0..7)
 *   - 16 Velocity Pads:
 *       * Drum Mode (Ch 10): Notes 36..51 -> PAD_DOWN / PAD_UP (0..15)
 *       * Session Mode:      Row 1 Notes 96..103 (0..7), Row 2 Notes 112..119 (8..15)
 *   - Transport Buttons:     CC 115=PLAY, 114=STOP, 117=REC, 116=QUANTIZE, 118=LOOP
 *   - Scene / Bank Buttons:  CC 104=BANK A (0), CC 105=BANK B (1)
 *   - RGB Pad LED Feedback:  Novation RGB SysEx (F0 00 20 29 02 0F 03 03 <led> <r7> <g7> <b7> F7)
 * ============================================================================ */

static bool novation_launchkey_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC) {
        if (in_ev->id >= 21 && in_ev->id <= 28) {
            out_ev->type = P4_SURF_EVT_KNOB;
            out_ev->index = (uint8_t)(in_ev->id - 21);
            out_ev->value = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
        if (in_ev->id == 104 || in_ev->id == 105) {
            if (in_ev->value > 0.5f) {
                out_ev->type = P4_SURF_EVT_BANK;
                out_ev->index = (uint8_t)(in_ev->id - 104);
                out_ev->value = 1.0f;
                out_ev->is_relative = false;
                return true;
            }
        }
        if (in_ev->id >= 114 && in_ev->id <= 118 && in_ev->value > 0.5f) {
            static const uint8_t map[5] = { 1, 0, 3, 2, 4 }; /* STOP, PLAY, QUANT, REC, LOOP */
            out_ev->type = P4_SURF_EVT_TRANSPORT;
            out_ev->index = map[in_ev->id - 114];
            out_ev->value = 1.0f;
            out_ev->is_relative = false;
            return true;
        }
    } else if (in_ev->type == P4_EVT_NOTE_ON || in_ev->type == P4_EVT_NOTE_OFF) {
        int pad = -1;
        if (in_ev->channel == 9 && in_ev->id >= 36 && in_ev->id <= 51) {
            pad = (int)(in_ev->id - 36);
        } else if (in_ev->channel == 0 && in_ev->id >= 96 && in_ev->id <= 103) {
            pad = (int)(in_ev->id - 96);
        } else if (in_ev->channel == 0 && in_ev->id >= 112 && in_ev->id <= 119) {
            pad = 8 + (int)(in_ev->id - 112);
        }
        if (pad >= 0) {
            out_ev->type = (in_ev->type == P4_EVT_NOTE_ON) ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
            out_ev->index = (uint8_t)pad;
            out_ev->value = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
    }
    return false;
}

static esp_err_t novation_launchkey_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* Launchkey Mk3/Mk4 Session LED index: top row 0x60..0x67, bottom row 0x70..0x77 */
    uint8_t led_idx = (pad_idx < 8) ? (uint8_t)(0x60 + pad_idx) : (uint8_t)(0x70 + (pad_idx - 8));
    uint8_t sysex[13] = {
        0xF0, 0x00, 0x20, 0x29, 0x02, 0x0F,
        0x03, 0x03, led_idx,
        (uint8_t)(r >> 1), (uint8_t)(g >> 1), (uint8_t)(b >> 1),
        0xF7
    };
    return p4_usb_midi_send_sysex(sysex, sizeof(sysex));
}

const p4_midi_profile_t p4_profile_novation_launchkey_mini_mk3 = {
    .name = "Novation Launchkey Mini Mk3",
    .vid = 0x1235,
    .pid = 0x0102,
    .translate = novation_launchkey_translate,
    .set_pad_rgb = novation_launchkey_set_pad_rgb,
    .set_oled_text = NULL,
};

const p4_midi_profile_t p4_profile_novation_launchkey_mini_mk4 = {
    .name = "Novation Launchkey Mini Mk4",
    .vid = 0x1235,
    .pid = 0x0142,
    .translate = novation_launchkey_translate,
    .set_pad_rgb = novation_launchkey_set_pad_rgb,
    .set_oled_text = NULL,
};

const p4_midi_profile_t p4_profile_novation_launchkey_mk3 = {
    .name = "Novation Launchkey 25 Mk3",
    .vid = 0x1235,
    .pid = 0x0134,
    .translate = novation_launchkey_translate,
    .set_pad_rgb = novation_launchkey_set_pad_rgb,
    .set_oled_text = NULL,
};
