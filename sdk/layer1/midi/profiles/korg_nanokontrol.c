#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"

/* ============================================================================
 * KORG nanoKONTROL2 (VID=0x0944, PID=0x0117)
 *   - 8 Rotary Knobs:        CC 16..23 -> P4_SURF_EVT_KNOB (0..7)
 *   - 8 Channel Faders:      CC 0..7   -> P4_SURF_EVT_KNOB (8..15)
 *   - 8 Solo Buttons (S):    CC 32..39 -> P4_SURF_EVT_PAD_DOWN / PAD_UP (0..7)
 *   - 8 Mute Buttons (M):    CC 48..55 -> P4_SURF_EVT_PAD_DOWN / PAD_UP (8..15)
 *   - Transport Controls:    CC 41=PLAY, 42=STOP, 45=REC, 46=LOOP (Cycle), 60=QUANTIZE (Set)
 *   - Track < / > Buttons:   CC 58=BANK A (0), CC 59=BANK B (1)
 *   - Button LED Feedback:   MIDI CC echo on Ch 1 (CC 32..39 / 48..55, value 127=ON, 0=OFF)
 * ============================================================================ */

static bool korg_nanokontrol_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type != P4_EVT_CC) return false;

    /* 8 Rotary Knobs (CC 16..23 -> index 0..7) */
    if (in_ev->id >= 16 && in_ev->id <= 23) {
        out_ev->type = P4_SURF_EVT_KNOB;
        out_ev->index = (uint8_t)(in_ev->id - 16);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }

    /* 8 Faders (CC 0..7 -> index 8..15) */
    if (in_ev->id <= 7) {
        out_ev->type = P4_SURF_EVT_KNOB;
        out_ev->index = (uint8_t)(8 + in_ev->id);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }

    /* 8 Solo Buttons (CC 32..39 -> pads 0..7) */
    if (in_ev->id >= 32 && in_ev->id <= 39) {
        out_ev->type = (in_ev->value > 0.5f) ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
        out_ev->index = (uint8_t)(in_ev->id - 32);
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }

    /* 8 Mute Buttons (CC 48..55 -> pads 8..15) */
    if (in_ev->id >= 48 && in_ev->id <= 55) {
        out_ev->type = (in_ev->value > 0.5f) ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
        out_ev->index = (uint8_t)(8 + (in_ev->id - 48));
        out_ev->value = in_ev->value;
        out_ev->is_relative = false;
        return true;
    }

    /* Track < / > (CC 58 / 59 -> Bank A / B) */
    if ((in_ev->id == 58 || in_ev->id == 59) && in_ev->value > 0.5f) {
        out_ev->type = P4_SURF_EVT_BANK;
        out_ev->index = (uint8_t)(in_ev->id - 58);
        out_ev->value = 1.0f;
        out_ev->is_relative = false;
        return true;
    }

    /* Transport Buttons (press only) */
    if (in_ev->value > 0.5f) {
        int tr = -1;
        switch (in_ev->id) {
            case 41: tr = 0; break; /* PLAY */
            case 42: tr = 1; break; /* STOP */
            case 45: tr = 2; break; /* REC */
            case 60: tr = 3; break; /* QUANTIZE (Marker Set) */
            case 46: tr = 4; break; /* LOOP (Cycle) */
            default: break;
        }
        if (tr >= 0) {
            out_ev->type = P4_SURF_EVT_TRANSPORT;
            out_ev->index = (uint8_t)tr;
            out_ev->value = 1.0f;
            out_ev->is_relative = false;
            return true;
        }
    }

    return false;
}

static esp_err_t korg_nanokontrol_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* nanoKONTROL2 uses monochrome red LEDs controlled via CC value (127=ON, 0=OFF) in External LED mode */
    uint8_t cc = (pad_idx < 8) ? (uint8_t)(32 + pad_idx) : (uint8_t)(48 + (pad_idx - 8));
    uint8_t val = (r > 0 || g > 0 || b > 0) ? 127 : 0;
    return p4_usb_midi_send_cc(0, cc, val);
}

const p4_midi_profile_t p4_profile_korg_nanokontrol2 = {
    .name = "KORG nanoKONTROL2",
    .vid = 0x0944,
    .pid = 0x0117,
    .translate = korg_nanokontrol_translate,
    .set_pad_rgb = korg_nanokontrol_set_pad_rgb,
    .set_oled_text = NULL,
};
