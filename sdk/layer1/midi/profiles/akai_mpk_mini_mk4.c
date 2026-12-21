#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"

/* ============================================================================
 * Akai MPK Mini Mk4 (VID=0x09E8, PID=0x005D)
 *   - 8 Knobs (supports all factory Programs):
 *       * Program 1 / MPC:     CC 14..21  -> P4_SURF_EVT_KNOB (0..7)
 *       * DAW / Template:      CC 70..77  -> P4_SURF_EVT_KNOB (0..7)
 *       * Synth / General:     CC 22..29, CC 102..109, or any user CC 1..113 (excl. 64 Sustain)
 *   - 8 Pads x 2 Banks:        Ch 10 (index 9), Notes 36..51 -> PAD_DOWN / PAD_UP (0..15)
 *   - Transport / Perf:        CC 115=STOP, 116=PLAY, 117=REC, 118=QUANTIZE, 119=LOOP
 *   - Hardware Feedback:       RGB Pad LEDs via Akai Manufacturer 0x47 SysEx
 * ============================================================================ */

static bool akai_mpk4_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC) {
        if (in_ev->id >= 115 && in_ev->id <= 119 && in_ev->value > 0.5f) {
            static const uint8_t map[5] = { 1, 0, 2, 3, 4 }; /* STOP, PLAY, REC, QUANT, LOOP */
            out_ev->type = P4_SURF_EVT_TRANSPORT;
            out_ev->index = map[in_ev->id - 115];
            out_ev->value = 1.0f;
            out_ev->is_relative = false;
            return true;
        }
        if (in_ev->id == 64) {
            return false; /* Keep Sustain pedal for the synth engine */
        }

        int knob = -1;
        if (in_ev->id >= 70 && in_ev->id <= 77) {
            knob = (int)(in_ev->id - 70);
        } else if (in_ev->id >= 14 && in_ev->id <= 21) {
            knob = (int)(in_ev->id - 14);
        } else if (in_ev->id >= 22 && in_ev->id <= 29) {
            knob = (int)(in_ev->id - 22);
        } else if (in_ev->id >= 102 && in_ev->id <= 109) {
            knob = (int)(in_ev->id - 102);
        } else if (in_ev->id >= 1 && in_ev->id <= 114) {
            /* Map any custom/factory Akai Program knob CC (e.g. CC 1, 10, 91, 93) cleanly into 0..7 */
            switch (in_ev->id) {
                case 1:  knob = 0; break; /* Mod / Morph */
                case 93: knob = 4; break; /* Chorus */
                case 94: knob = 5; break; /* Delay */
                case 91: knob = 6; break; /* Reverb */
                case 7:  knob = 7; break; /* Master / Gain */
                default: knob = (int)((in_ev->id - 1u) & 7u); break;
            }
        }
        if (knob >= 0) {
            out_ev->type = P4_SURF_EVT_KNOB;
            out_ev->index = (uint8_t)knob;
            out_ev->value = in_ev->value;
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

static esp_err_t akai_mpk4_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* Akai RGB pad feedback SysEx (Manufacturer ID 0x47, Product 0x5D) */
    uint8_t sysex[10] = {
        0xF0, 0x47, 0x00, 0x5D, 0x65,
        pad_idx, (uint8_t)(r >> 1), (uint8_t)(g >> 1), (uint8_t)(b >> 1),
        0xF7
    };
    return p4_usb_midi_send_sysex(sysex, sizeof(sysex));
}

const p4_midi_profile_t p4_profile_akai_mpk_mini_mk4 = {
    .name = "Akai MPK Mini Mk4",
    .vid = 0x09E8,
    .pid = 0x005D,
    .translate = akai_mpk4_translate,
    .set_pad_rgb = akai_mpk4_set_pad_rgb,
    .set_oled_text = NULL,
};
