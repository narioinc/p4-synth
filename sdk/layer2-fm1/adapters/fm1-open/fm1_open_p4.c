#include "fm1_engine_control.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_dsp.h"
#include "p4synth/p4_controls.h"

void fm1_open_engine_init(uint32_t sample_rate)
{
    p4_poly_synth_t *s = p4_poly_synth_default();
    p4_poly_synth_init(s, sample_rate ? sample_rate : 44100U);
}

void fm1_open_note_on(uint8_t channel, uint8_t note, uint8_t velocity)
{
    p4_event_t ev = {
        .type = P4_EVT_NOTE_ON,
        .channel = channel,
        .id = note,
        .value = (float)velocity / 127.0f,
    };
    p4_audio_post_event(&ev);
}

void fm1_open_note_off(uint8_t channel, uint8_t note)
{
    p4_event_t ev = {
        .type = P4_EVT_NOTE_OFF,
        .channel = channel,
        .id = note,
        .value = 0.0f,
    };
    p4_audio_post_event(&ev);
}

void fm1_open_cc(uint8_t channel, uint8_t cc, uint8_t value)
{
    (void)channel;
    p4_controls_handle_midi_cc(cc, (float)value / 127.0f);
}

void fm1_open_set_param(uint16_t param_id, float normalized_value)
{
    p4_ctrl_set_value(param_id, normalized_value, P4_CTRL_SRC_INTERNAL);
}

void fm1_open_program_change(uint8_t program)
{
    p4_ctrl_set_value(P4_POLY_CTRL_WAVEFORM, (float)(program & 3U) / 3.0f, P4_CTRL_SRC_INTERNAL);
}
