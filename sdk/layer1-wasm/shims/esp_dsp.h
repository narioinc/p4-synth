#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static inline esp_err_t dsps_fft2r_init_fc32(float *fft_table_buff, int table_size)
{
    (void)fft_table_buff; (void)table_size;
    return ESP_OK;
}

static inline void dsps_wind_hann_f32(float *window, int len)
{
    if (!window || len <= 1) return;
    const float k = (float)(2.0 * M_PI) / (float)(len - 1);
    for (int i = 0; i < len; i++) {
        window[i] = 0.5f * (1.0f - cosf(k * (float)i));
    }
}

static inline esp_err_t dsps_bit_rev_fc32(float *data, int N)
{
    int j = 0;
    for (int i = 1; i < N; i++) {
        int bit = N >> 1;
        while (j & bit) { j ^= bit; bit >>= 1; }
        j ^= bit;
        if (i < j) {
            float tr = data[2 * i], ti = data[2 * i + 1];
            data[2 * i] = data[2 * j]; data[2 * i + 1] = data[2 * j + 1];
            data[2 * j] = tr;          data[2 * j + 1] = ti;
        }
    }
    return ESP_OK;
}

static inline esp_err_t dsps_fft2r_fc32(float *data, int N)
{
    /* Standard Cooley-Tukey decimation-in-frequency radix-2 FFT (matches ESP-DSP convention before bit_rev) */
    for (int step = N; step >= 2; step >>= 1) {
        int half = step >> 1;
        float ang = (float)(-2.0 * M_PI / (double)step);
        for (int i = 0; i < N; i += step) {
            for (int k = 0; k < half; k++) {
                float wr = cosf(ang * (float)k);
                float wi = sinf(ang * (float)k);
                int idx0 = 2 * (i + k);
                int idx1 = 2 * (i + k + half);
                float u_r = data[idx0],     u_i = data[idx0 + 1];
                float v_r = data[idx1],     v_i = data[idx1 + 1];
                float d_r = u_r - v_r,      d_i = u_i - v_i;
                data[idx0]     = u_r + v_r;
                data[idx0 + 1] = u_i + v_i;
                data[idx1]     = d_r * wr - d_i * wi;
                data[idx1 + 1] = d_r * wi + d_i * wr;
            }
        }
    }
    return ESP_OK;
}

static inline esp_err_t dsps_biquad_gen_lpf_f32(float *coeffs, float f, float qFactor)
{
    if (!coeffs) return ESP_ERR_INVALID_ARG;
    if (f < 0.0005f) f = 0.0005f;
    if (f > 0.495f)  f = 0.495f;
    if (qFactor < 0.1f) qFactor = 0.1f;
    float w0 = (float)(2.0 * M_PI) * f;
    float c = cosf(w0), s = sinf(w0);
    float alpha = s / (2.0f * qFactor);
    float inv_a0 = 1.0f / (1.0f + alpha);
    coeffs[0] = ((1.0f - c) * 0.5f) * inv_a0;
    coeffs[1] = (1.0f - c) * inv_a0;
    coeffs[2] = ((1.0f - c) * 0.5f) * inv_a0;
    coeffs[3] = (-2.0f * c) * inv_a0;
    coeffs[4] = (1.0f - alpha) * inv_a0;
    return ESP_OK;
}

static inline esp_err_t dsps_biquad_f32(const float *input, float *output, int len, float *coef, float *w)
{
    float b0 = coef[0], b1 = coef[1], b2 = coef[2], a1 = coef[3], a2 = coef[4];
    float w0 = w[0], w1 = w[1];
    for (int i = 0; i < len; i++) {
        float x = input[i];
        float d0 = x - a1 * w0 - a2 * w1;
        output[i] = b0 * d0 + b1 * w0 + b2 * w1;
        w1 = w0;
        w0 = d0;
    }
    w[0] = w0;
    w[1] = w1;
    return ESP_OK;
}

static inline esp_err_t dsps_mulc_f32(const float *input, float *output, int len, float C, int step_in, int step_out)
{
    for (int i = 0; i < len; i++) {
        output[i * step_out] = input[i * step_in] * C;
    }
    return ESP_OK;
}

static inline esp_err_t dsps_add_f32(const float *in1, const float *in2, float *output, int len, int s1, int s2, int so)
{
    for (int i = 0; i < len; i++) {
        output[i * so] = in1[i * s1] + in2[i * s2];
    }
    return ESP_OK;
}
