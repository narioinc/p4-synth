#pragma once
#include <math.h>
#include <stddef.h>
#include "esp_err.h"

/* Pure-C radix-2 FFT shim matching ESP-DSP dsps_fft2r_fc32 / dsps_bit_rev_fc32 for host tests */
static inline esp_err_t dsps_fft2r_init_fc32(float *fft_table_buff, int table_size)
{
    (void)fft_table_buff; (void)table_size;
    return ESP_OK;
}

static inline esp_err_t dsps_fft2r_fc32(float *data, int N)
{
    /* Decimation-in-frequency radix-2 FFT (produces bit-reversed output, matching ESP-DSP) */
    for (int len = N; len >= 2; len >>= 1) {
        int half = len >> 1;
        double ang = -6.28318530717958647692 / (double)len;
        double wlen_r = cos(ang), wlen_i = sin(ang);
        for (int i = 0; i < N; i += len) {
            double wr = 1.0, wi = 0.0;
            for (int j = 0; j < half; j++) {
                int i1 = (i + j) * 2;
                int i2 = (i + j + half) * 2;
                double u_r = data[i1],     u_i = data[i1 + 1];
                double v_r = data[i2],     v_i = data[i2 + 1];
                double d_r = u_r - v_r,    d_i = u_i - v_i;
                data[i1]     = (float)(u_r + v_r);
                data[i1 + 1] = (float)(u_i + v_i);
                data[i2]     = (float)(d_r * wr - d_i * wi);
                data[i2 + 1] = (float)(d_r * wi + d_i * wr);
                double nwr = wr * wlen_r - wi * wlen_i;
                wi = wr * wlen_i + wi * wlen_r;
                wr = nwr;
            }
        }
    }
    return ESP_OK;
}

static inline esp_err_t dsps_bit_rev_fc32(float *data, int N)
{
    int j = 0;
    for (int i = 1; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float tr = data[i * 2], ti = data[i * 2 + 1];
            data[i * 2] = data[j * 2]; data[i * 2 + 1] = data[j * 2 + 1];
            data[j * 2] = tr;          data[j * 2 + 1] = ti;
        }
    }
    return ESP_OK;
}
