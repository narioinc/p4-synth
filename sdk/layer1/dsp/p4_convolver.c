#include "p4synth/p4_convolver.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_dsp.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static bool s_fft_inited = false;

static void ensure_fft_init(void)
{
    if (!s_fft_inited) {
        dsps_fft2r_init_fc32(NULL, P4_CONV_FFT_SIZE);
        s_fft_inited = true;
    }
}

static void fft_forward(float *cplx, int n)
{
    dsps_fft2r_fc32(cplx, n);
    dsps_bit_rev_fc32(cplx, n);
}

static void fft_inverse(float *cplx, int n)
{
    for (int i = 0; i < n; i++) cplx[i * 2 + 1] = -cplx[i * 2 + 1];
    dsps_fft2r_fc32(cplx, n);
    dsps_bit_rev_fc32(cplx, n);
    const float inv = 1.0f / (float)n;
    for (int i = 0; i < n; i++) {
        cplx[i * 2]     *= inv;
        cplx[i * 2 + 1] *= -inv;
    }
}

bool p4_convolver_init(p4_convolver_t *c, float sample_rate)
{
    if (!c) return false;
    memset(c, 0, sizeof(*c));
    c->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
    c->mix = 0.35f;
    ensure_fft_init();

    size_t part_floats = (size_t)P4_CONV_MAX_PARTS * (size_t)(P4_CONV_FFT_SIZE * 2);
    c->ir_parts = (float *)heap_caps_calloc(part_floats, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    c->fdl      = (float *)heap_caps_calloc(part_floats, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!c->ir_parts || !c->fdl) {
        p4_convolver_free(c);
        return false;
    }
    return p4_convolver_load_preset(c, P4_IR_STUDIO_ROOM);
}

void p4_convolver_free(p4_convolver_t *c)
{
    if (!c) return;
    if (c->ir_parts) free(c->ir_parts);
    if (c->fdl)      free(c->fdl);
    memset(c, 0, sizeof(*c));
}

bool p4_convolver_load_ir(p4_convolver_t *c, const float *ir, size_t len)
{
    if (!c || !c->ir_parts || !c->fdl || !ir || len == 0) return false;
    ensure_fft_init();

    size_t max_len = (size_t)P4_CONV_MAX_PARTS * (size_t)P4_CONV_BLOCK_SIZE;
    if (len > max_len) len = max_len;
    uint16_t parts = (uint16_t)((len + P4_CONV_BLOCK_SIZE - 1u) / P4_CONV_BLOCK_SIZE);
    if (parts == 0) parts = 1;

    memset(c->fdl, 0, (size_t)P4_CONV_MAX_PARTS * (size_t)(P4_CONV_FFT_SIZE * 2) * sizeof(float));
    memset(c->in_prev, 0, sizeof(c->in_prev));
    memset(c->in_prev_r, 0, sizeof(c->in_prev_r));
    c->fdl_head = 0;

    /* Compute RMS energy normalization so arbitrary IRs maintain unity perceived gain */
    float energy = 1e-6f;
    for (size_t i = 0; i < len; i++) energy += ir[i] * ir[i];
    float norm = 0.85f / sqrtf(energy);

    for (uint16_t p = 0; p < parts; p++) {
        float *dst = &c->ir_parts[(size_t)p * (size_t)(P4_CONV_FFT_SIZE * 2)];
        memset(dst, 0, (size_t)(P4_CONV_FFT_SIZE * 2) * sizeof(float));
        size_t base = (size_t)p * P4_CONV_BLOCK_SIZE;
        for (size_t k = 0; k < P4_CONV_BLOCK_SIZE && base + k < len; k++) {
            dst[k * 2] = ir[base + k] * norm;
        }
        fft_forward(dst, P4_CONV_FFT_SIZE);
    }

    c->num_parts = parts;
    c->ready = true;
    return true;
}

bool p4_convolver_load_preset(p4_convolver_t *c, p4_ir_preset_t preset)
{
    if (!c) return false;
    const size_t len = (preset == P4_IR_CAB_4X12) ? 512u : 2048u;
    float *tmp = (float *)heap_caps_calloc(len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) return false;

    uint32_t rng = 0x55AA1234u;
    for (size_t i = 0; i < len; i++) {
        rng = rng * 1664525u + 1013904223u;
        float nz = (float)((int32_t)rng) * (1.0f / 2147483648.0f);
        float t = (float)i / (float)len;
        if (preset == P4_IR_SPRING_TANK) {
            float chirp = sinf(2.0f * (float)M_PI * (90.0f + 900.0f * (1.0f - t)) * ((float)i / c->sr));
            tmp[i] = (nz * 0.55f + chirp * 0.45f) * expf(-4.5f * t);
        } else if (preset == P4_IR_CAB_4X12) {
            /* Resonant low-mid thump + smooth high rolloff */
            float r1 = sinf(2.0f * (float)M_PI * 115.0f * ((float)i / c->sr)) * expf(-10.0f * t);
            float r2 = sinf(2.0f * (float)M_PI * 2400.0f * ((float)i / c->sr)) * expf(-24.0f * t);
            tmp[i] = (i == 0 ? 0.5f : 0.0f) + r1 * 0.4f + r2 * 0.25f + nz * 0.08f * expf(-16.0f * t);
        } else {
            tmp[i] = (i == 0 ? 0.6f : 0.0f) + nz * expf(-5.5f * t);
        }
    }
    bool ok = p4_convolver_load_ir(c, tmp, len);
    free(tmp);
    return ok;
}

bool p4_convolver_load_wav(p4_convolver_t *c, const char *wav_path)
{
    if (!c || !wav_path) return false;
    FILE *f = fopen(wav_path, "rb");
    if (!f) return false;
    uint8_t hdr[44];
    if (fread(hdr, 1, 44, f) != 44 || memcmp(hdr, "RIFF", 4) != 0) { fclose(f); return false; }
    uint16_t ch = (uint16_t)(hdr[22] | (hdr[23] << 8));
    if (ch < 1 || ch > 2) { fclose(f); return false; }

    size_t max_len = (size_t)P4_CONV_MAX_PARTS * (size_t)P4_CONV_BLOCK_SIZE;
    float *tmp = (float *)heap_caps_calloc(max_len, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tmp) { fclose(f); return false; }

    int16_t buf[256];
    size_t got = 0;
    while (got < max_len) {
        size_t want = max_len - got;
        size_t chunk = 256u / ch;
        if (want > chunk) want = chunk;
        size_t rd = fread(buf, sizeof(int16_t) * ch, want, f);
        if (rd == 0) break;
        for (size_t i = 0; i < rd; i++) {
            tmp[got++] = (ch == 1 ? (float)buf[i] : 0.5f * ((float)buf[i * 2] + (float)buf[i * 2 + 1])) * (1.0f / 32768.0f);
        }
    }
    fclose(f);
    bool ok = (got > 0) && p4_convolver_load_ir(c, tmp, got);
    free(tmp);
    return ok;
}

void p4_convolver_set_mix(p4_convolver_t *c, float mix)
{
    if (!c) return;
    c->mix = fmaxf(0.0f, fminf(mix, 1.0f));
}

void IRAM_ATTR p4_convolver_process_block(p4_convolver_t *c, float *left, float *right, size_t n)
{
    if (!c || !c->ready || n != P4_CONV_BLOCK_SIZE || c->mix <= 0.001f) return;

    /* 1. Real-packed TRUE-STEREO single-FFT trick: pack L into Re, R into Im!
     *    Because h[n] is real, (L + j*R) * h == (L * h) + j*(R * h) in ONE complex FFT/IFFT! */
    for (int i = 0; i < P4_CONV_BLOCK_SIZE; i++) {
        c->fft_work[i * 2]                              = c->in_prev[i];
        c->fft_work[i * 2 + 1]                          = c->in_prev_r[i];
        c->fft_work[(i + P4_CONV_BLOCK_SIZE) * 2]       = left[i];
        c->fft_work[(i + P4_CONV_BLOCK_SIZE) * 2 + 1]   = right[i];
        c->in_prev[i]   = left[i];
        c->in_prev_r[i] = right[i];
    }
    fft_forward(c->fft_work, P4_CONV_FFT_SIZE);

    /* 2. Push into Frequency Delay Line (FDL) */
    float *slot = &c->fdl[(size_t)c->fdl_head * (size_t)(P4_CONV_FFT_SIZE * 2)];
    memcpy(slot, c->fft_work, (size_t)(P4_CONV_FFT_SIZE * 2) * sizeof(float));

    /* 3. Complex multiply-accumulate across all active IR partitions */
    memset(c->acc_spec, 0, sizeof(c->acc_spec));
    const uint16_t np = c->num_parts;
    for (uint16_t p = 0; p < np; p++) {
        uint16_t fidx = (uint16_t)((c->fdl_head + np - p) % np);
        const float *X = &c->fdl[(size_t)fidx * (size_t)(P4_CONV_FFT_SIZE * 2)];
        const float *H = &c->ir_parts[(size_t)p * (size_t)(P4_CONV_FFT_SIZE * 2)];
        for (int k = 0; k < P4_CONV_FFT_SIZE; k++) {
            float xr = X[k * 2], xi = X[k * 2 + 1];
            float hr = H[k * 2], hi = H[k * 2 + 1];
            c->acc_spec[k * 2]     += xr * hr - xi * hi;
            c->acc_spec[k * 2 + 1] += xr * hi + xi * hr;
        }
    }
    c->fdl_head = (uint16_t)((c->fdl_head + 1u) % np);

    /* 4. Inverse FFT -> extract true stereo Re (L) and Im (R) from valid second half */
    fft_inverse(c->acc_spec, P4_CONV_FFT_SIZE);
    const float wet = c->mix;
    const float dry = 1.0f - wet * 0.45f;
    for (int i = 0; i < P4_CONV_BLOCK_SIZE; i++) {
        float wl = c->acc_spec[(i + P4_CONV_BLOCK_SIZE) * 2];
        float wr = c->acc_spec[(i + P4_CONV_BLOCK_SIZE) * 2 + 1];
        left[i]  = left[i]  * dry + wl * wet;
        right[i] = right[i] * dry + wr * wet;
    }
}
