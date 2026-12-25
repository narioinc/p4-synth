#pragma once
/**
 * @file fm1_engine_control.h
 * @brief Layer 2 Adapter: M-VAVE fm1_open Engine Control Interface for ESP32-P4.
 *
 * Maps official fm1_open note, CC, parameter, and program-change calls onto the
 * RISC-V / ESP-DSP Layer 1 runtime.
 */
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** @brief Initialize the fm1_open synthesis engine at sample_rate Hz. */
void fm1_open_engine_init(uint32_t sample_rate);
/** @brief Trigger MIDI Note On (channel [0..15], note [0..127], velocity [0..127]). */
void fm1_open_note_on(uint8_t channel, uint8_t note, uint8_t velocity);
/** @brief Trigger MIDI Note Off (channel [0..15], note [0..127]). */
void fm1_open_note_off(uint8_t channel, uint8_t note);
/** @brief Apply MIDI Control Change (channel [0..15], cc [0..127], value [0..127]). */
void fm1_open_cc(uint8_t channel, uint8_t cc, uint8_t value);
/** @brief Update an internal fm1_open parameter by ID with normalized value [0.0 .. 1.0]. */
void fm1_open_set_param(uint16_t param_id, float normalized_value);
/** @brief Switch active fm1_open voice program [0..127]. */
void fm1_open_program_change(uint8_t program);

#ifdef __cplusplus
}
#endif
