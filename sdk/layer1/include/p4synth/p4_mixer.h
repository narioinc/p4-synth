#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_mixer.h
 * @brief 8-Channel Stereo Mixer, Aux Sends, Sidechain Ducker & Master Bus Limiter.
 *
 * Provides per-channel 3-band EQ (low-shelf 120 Hz, mid-peak 1 kHz, high-shelf 6 kHz),
 * equal-power stereo pan, 2 stereo Aux sends (e.g. Reverb & Delay), Mute/Solo,
 * sidechain ducking (e.g. Kick channel ducks Bass/Pad channels), a true-peak
 * lookahead brickwall master limiter, and smoothed RMS/peak level metering.
 */

#define P4_MIXER_MAX_CHANNELS 8
#define P4_MIXER_NUM_AUX      2

typedef struct {
    float b0, b1, b2, a1, a2;
    float z1_l, z2_l, z1_r, z2_r;
} p4_mix_biquad_t;

typedef struct {
    float gain;              /*!< Channel fader gain [0.0 .. 2.0] (1.0 = 0 dB) */
    float pan;               /*!< Stereo pan [-1.0 = full left, 0.0 = center, +1.0 = full right] */
    float eq_low_db;         /*!< Low-shelf 120 Hz gain in dB [-12.0 .. +12.0] */
    float eq_mid_db;         /*!< Mid-peak 1000 Hz gain in dB [-12.0 .. +12.0] */
    float eq_high_db;        /*!< High-shelf 6000 Hz gain in dB [-12.0 .. +12.0] */
    float aux_send[P4_MIXER_NUM_AUX]; /*!< Post-fader aux send levels [0.0 .. 1.0] */
    float sidechain_duck;    /*!< Ducking depth driven by sidechain_src_ch [0.0 .. 1.0] */
    bool  mute;
    bool  solo;
} p4_mix_ch_params_t;

typedef struct {
    p4_mix_ch_params_t params;
    p4_mix_biquad_t    eq_lo;
    p4_mix_biquad_t    eq_mid;
    p4_mix_biquad_t    eq_hi;
    float              rms_l;
    float              rms_r;
    float              peak;
} p4_mix_channel_t;

typedef struct {
    float            sample_rate;
    uint8_t          num_channels;
    int8_t           sidechain_src_ch; /*!< Channel index driving sidechain envelope (-1 = off) */
    float            sc_env;           /*!< Smoothed sidechain trigger envelope [0.0 .. 1.0] */
    float            master_gain;      /*!< Master bus gain [0.0 .. 2.0] */
    float            limiter_thresh;   /*!< Master limiter ceiling [0.2 .. 1.0] (default 0.95) */
    float            limiter_gain;     /*!< Current limiter gain reduction multiplier [0.0 .. 1.0] */
    float            master_rms_l;
    float            master_rms_r;
    float            master_peak_l;
    float            master_peak_r;
    p4_mix_channel_t ch[P4_MIXER_MAX_CHANNELS];
} p4_mixer_t;

/**
 * @brief Initialize an N-channel stereo mixer with unity gains and flat 3-band EQs.
 */
void p4_mixer_init(p4_mixer_t *m, float sample_rate, uint8_t num_channels);

/**
 * @brief Update channel strip parameters and recompute 3-band EQ biquad coefficients.
 */
void p4_mixer_set_channel(p4_mixer_t *m, uint8_t ch_idx, const p4_mix_ch_params_t *params);

/**
 * @brief Configure sidechain trigger channel (-1 disables sidechain ducking).
 */
void p4_mixer_set_sidechain_source(p4_mixer_t *m, int8_t src_ch);

/**
 * @brief Mix all channels into master stereo out and optional aux send buses.
 *
 * @param m        Mixer instance.
 * @param in_l     Array of num_channels pointers to left input buffers (NULL entry = silent).
 * @param in_r     Array of num_channels pointers to right input buffers (NULL entry = mono from in_l).
 * @param aux_l    Optional array of P4_MIXER_NUM_AUX left aux send outputs (may be NULL).
 * @param aux_r    Optional array of P4_MIXER_NUM_AUX right aux send outputs (may be NULL).
 * @param out_l    Master stereo left output buffer (overwritten).
 * @param out_r    Master stereo right output buffer (overwritten).
 * @param frames   Number of stereo frames in this audio block.
 */
void p4_mixer_process(p4_mixer_t *m,
                      const float * const *in_l, const float * const *in_r,
                      float * const *aux_l, float * const *aux_r,
                      float *out_l, float *out_r,
                      uint32_t frames);

/**
 * @brief Return current master limiter gain reduction in dB (0.0 dB = no limiting, negative = active).
 */
float p4_mixer_get_limiter_gr_db(const p4_mixer_t *m);

#ifdef __cplusplus
}
#endif
