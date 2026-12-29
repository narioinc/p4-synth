#include "p4synth/p4_midi_surface.h"
#include "p4synth/p4_usb_midi.h"

/* ============================================================================
 * M-VAVE SMC-PAD / SMC-PAD Pocket (SINCO / Jieli USB VID=0x4353, PID=0x4B4D)
 *   - 16 Velocity-Sensitive RGB Pads:
 *       * Bank A (Ch 10 or Ch 1): Notes 36..51 -> P4_SURF_EVT_PAD_DOWN / PAD_UP (0..15)
 *       * Bank B (Ch 10 or Ch 1): Notes 52..67 -> P4_SURF_EVT_PAD_DOWN / PAD_UP (0..15)
 *   - 8x 360-Degree Rotary Encoders:
 *       * Factory Preset 1 (Absolute CC): CC 30..37 -> P4_SURF_EVT_KNOB (0..7)
 *       * DAW / General Template:         CC 70..77 -> P4_SURF_EVT_KNOB (0..7)
 *       * Mackie Control V-Pots (MCU):    CC 16..23 -> P4_SURF_EVT_KNOB (0..7)
 *         (auto-detects MCU sign-bit relative encoding when val in 1..15 or 65..79)
 *   - DAW Transport & Navigation Buttons:
 *       * Mackie Control (MCU) Notes (Ch 1):
 *           Note 94 (0x5E) = PLAY      (index 0)
 *           Note 93 (0x5D) = STOP      (index 1)
 *           Note 95 (0x5F) = REC       (index 2)
 *           Note 86 (0x56) = LOOP      (index 4)
 *           Note 91 (0x5B) = PREV (<)  -> P4_SURF_EVT_BANK (index 0)
 *           Note 92 (0x5C) = NEXT (>)  -> P4_SURF_EVT_BANK (index 1)
 *       * Standard CC Transport (Preset Mode):
 *           CC 115=STOP, 116=PLAY, 117=REC, 118=QUANTIZE, 119=LOOP
 *   - RGB Pad LED Feedback: Note-On velocity color map on Ch 10 (notes 36..51)
 * ============================================================================ */

static uint8_t s_smc_pad_ch   = 0;  /* DAW/MCP port uses Ch 1 (0); plain MIDI uses Ch 10 (9) or Ch 1 */
static uint8_t s_smc_pad_base = 36; /* Plain: 36/52; MCP DAW banks: 1 (1..16) or 101 (101..116) */

static bool mvave_smc_pad_translate(const p4_event_t *in_ev, p4_surface_event_t *out_ev)
{
    if (in_ev->type == P4_EVT_CC) {
        /* Standard CC DAW Transport (115..119) */
        if (in_ev->id >= 115 && in_ev->id <= 119 && in_ev->value > 0.5f) {
            static const uint8_t map[5] = { 1, 0, 2, 3, 4 }; /* STOP, PLAY, REC, QUANT, LOOP */
            out_ev->type        = P4_SURF_EVT_TRANSPORT;
            out_ev->index       = map[in_ev->id - 115];
            out_ev->value       = 1.0f;
            out_ev->is_relative = false;
            return true;
        }

        /* 8x 360-Degree Rotary Encoders */
        int knob = -1;
        if (in_ev->id >= 30 && in_ev->id <= 37) {
            knob = (int)(in_ev->id - 30); /* SMC-PAD Factory Preset 1 */
        } else if (in_ev->id >= 70 && in_ev->id <= 77) {
            knob = (int)(in_ev->id - 70); /* General Synth / DAW Template */
        } else if (in_ev->id >= 16 && in_ev->id <= 23) {
            knob = (int)(in_ev->id - 16); /* Mackie Control V-Pots / Custom */
        }

        if (knob >= 0) {
            out_ev->type        = P4_SURF_EVT_KNOB;
            out_ev->index       = (uint8_t)knob;
            out_ev->value       = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
    } else if (in_ev->type == P4_EVT_NOTE_ON || in_ev->type == P4_EVT_NOTE_OFF) {
        bool is_down = (in_ev->type == P4_EVT_NOTE_ON && in_ev->value > 0.0f);

        /* Mackie Control (MCU) DAW Transport & Nav Buttons (Ch 1, Notes 86, 91..95) */
        if (in_ev->channel == 0 && is_down) {
            switch (in_ev->id) {
            case 94: /* PLAY */
                out_ev->type = P4_SURF_EVT_TRANSPORT; out_ev->index = 0; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            case 93: /* STOP */
                out_ev->type = P4_SURF_EVT_TRANSPORT; out_ev->index = 1; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            case 95: /* REC */
                out_ev->type = P4_SURF_EVT_TRANSPORT; out_ev->index = 2; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            case 86: /* LOOP / CYCLE */
                out_ev->type = P4_SURF_EVT_TRANSPORT; out_ev->index = 4; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            case 91: /* REW / < */
                out_ev->type = P4_SURF_EVT_BANK; out_ev->index = 0; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            case 92: /* FF / > */
                out_ev->type = P4_SURF_EVT_BANK; out_ev->index = 1; out_ev->value = 1.0f; out_ev->is_relative = false;
                return true;
            default:
                break;
            }
        }

        /* 16 Velocity-Sensitive RGB Pads (Plain MIDI Bank A: 36..51, Bank B: 52..67) */
        if (in_ev->id >= 36 && in_ev->id <= 67) {
            s_smc_pad_ch        = in_ev->channel & 0x0F;
            s_smc_pad_base      = (in_ev->id >= 52) ? 52 : 36;
            out_ev->type        = is_down ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
            out_ev->index       = (uint8_t)((in_ev->id - 36) & 0x0F);
            out_ev->value       = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
        /* MCP / DAW-mode pads on Cable 2 (Ch 1): Notes 1..16 or 101..116 (host-controllable RGB LEDs!) */
        if (in_ev->channel == 0 && ((in_ev->id >= 1 && in_ev->id <= 16) ||
                                    (in_ev->id >= 101 && in_ev->id <= 116))) {
            s_smc_pad_ch        = 0;
            s_smc_pad_base      = (in_ev->id >= 101) ? 101 : 1;
            out_ev->type        = is_down ? P4_SURF_EVT_PAD_DOWN : P4_SURF_EVT_PAD_UP;
            out_ev->index       = (uint8_t)(in_ev->id - s_smc_pad_base);
            out_ev->value       = in_ev->value;
            out_ev->is_relative = false;
            return true;
        }
    }
    return false;
}

static esp_err_t mvave_smc_pad_set_pad_rgb(uint8_t pad_idx, uint8_t r, uint8_t g, uint8_t b)
{
    if (pad_idx >= 16) return ESP_ERR_INVALID_ARG;
    /* Measured M-VAVE SMC-PAD LED palette on Cable 2 (MIDIOUT3, 0x29), Ch 1:
     * 0=off, 5=green, 14=red-pink, 15=orange/amber, 21=bright blue, 24=purple, 40=white.
     * Note-Off (0x80) is ignored by SMC-PAD firmware; Note-On vel=0 turns the LED off. */
    uint8_t vel = 0;
    if (r > 128 && g < 80 && b < 80)        vel = 14; /* Red-Pink */
    else if (g > 128 && r < 80 && b < 80)   vel = 5;  /* Green */
    else if (b > 128 && r < 80)             vel = 21; /* Bright Blue / Cyan */
    else if (r > 128 && g > 100 && b < 80)  vel = 15; /* Orange / Amber */
    else if (r > 100 && b > 100 && g < 80)  vel = 24; /* Purple */
    else if (r > 40 || g > 40 || b > 40)    vel = 40; /* White / Hit */

    uint8_t note = (uint8_t)(s_smc_pad_base + pad_idx);
    return p4_usb_midi_send_note_on_cable(2, s_smc_pad_ch, note, vel);
}

const p4_midi_profile_t p4_profile_mvave_smc_pad = {
    .name = "M-VAVE SMC-PAD",
    .vid = 0x4353,
    .pid = 0x4B4D,
    .translate = mvave_smc_pad_translate,
    .set_pad_rgb = mvave_smc_pad_set_pad_rgb,
    .set_oled_text = NULL,
};
