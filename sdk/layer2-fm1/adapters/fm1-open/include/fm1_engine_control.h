#pragma once
/*
 * P4-1 Synth Layer 2 Adapter: fm1-open
 * Open-source RISC-V / ESP-DSP implementation of the M-VAVE fm1_open engine control API.
 */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void fm1_open_engine_init(uint32_t sample_rate);
void fm1_open_note_on(uint8_t channel, uint8_t note, uint8_t velocity);
void fm1_open_note_off(uint8_t channel, uint8_t note);
void fm1_open_cc(uint8_t channel, uint8_t cc, uint8_t value);
void fm1_open_set_param(uint16_t param_id, float normalized_value);
void fm1_open_program_change(uint8_t program);

#ifdef __cplusplus
}
#endif
