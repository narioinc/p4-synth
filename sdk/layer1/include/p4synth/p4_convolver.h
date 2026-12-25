#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_convolver.h
 * @brief Real-Packed Stereo Uniform Partitioned FFT Convolver (ESP-DSP PIE SIMD).
 *
 * Convolves stereo audio in 64-frame blocks against built-in or microSD `.wav`
 * impulse responses (up to 4096 samples / ~85 ms) using PSRAM frequency delay lines.
 */

#define P4_CONV_BLOCK_SIZE  64
#define P4_CONV_FFT_SIZE    128    /* 2 * P4_CONV_BLOCK_SIZE for overlap-save */
#define P4_CONV_MAX_PARTS   64     /* 64 * 64 = 4096 samples (~85 ms cab/spring/room IR) */

typedef enum {
    P4_IR_SPRING_TANK = 0,  /*!< Built-in vintage spring reverb IR */
    P4_IR_STUDIO_ROOM,      /*!< Built-in tight studio room IR */
    P4_IR_CAB_4X12,         /*!< Built-in resonant 4x12 speaker cabinet IR */
} p4_ir_preset_t;

typedef struct {
    float    sr;
    uint16_t num_parts;
    uint16_t fdl_head;
    float    mix;
    float   *ir_parts;      /*!< PSRAM: num_parts * (2 * P4_CONV_FFT_SIZE) complex interleaved */
    float   *fdl;           /*!< PSRAM: num_parts * (2 * P4_CONV_FFT_SIZE) frequency delay line */
    float    in_prev[P4_CONV_BLOCK_SIZE];
    float    in_prev_r[P4_CONV_BLOCK_SIZE]; /*!< Right channel overlap-save state (real-packed stereo!) */
    float    fft_work[P4_CONV_FFT_SIZE * 2];
    float    acc_spec[P4_CONV_FFT_SIZE * 2];
    bool     ready;
} p4_convolver_t;

/**
 * @brief Initialize a uniform partitioned FFT convolver (ESP-DSP PIE SIMD).
 */
bool p4_convolver_init(p4_convolver_t *c, float sample_rate);

/**
 * @brief Free PSRAM partition buffers.
 */
void p4_convolver_free(p4_convolver_t *c);

/**
 * @brief Load a built-in synthetic Impulse Response (Spring Tank, Studio Room, or 4x12 Cab).
 */
bool p4_convolver_load_preset(p4_convolver_t *c, p4_ir_preset_t preset);

/**
 * @brief Load a raw float32 mono Impulse Response (truncated to max 4096 samples) into FFT partitions.
 */
bool p4_convolver_load_ir(p4_convolver_t *c, const float *ir, size_t len);

/**
 * @brief Load a 16-bit PCM .wav Impulse Response from microSD into FFT partitions.
 */
bool p4_convolver_load_wav(p4_convolver_t *c, const char *wav_path);

/**
 * @brief Set dry/wet convolution mix (0..1).
 */
void p4_convolver_set_mix(p4_convolver_t *c, float mix);

/**
 * @brief Process a 64-frame stereo block (in-place, Core 1 safe, zero heap alloc).
 */
void p4_convolver_process_block(p4_convolver_t *c, float *left, float *right, size_t n);

#ifdef __cplusplus
}
#endif
