#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_sdcard.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "esp_heap_caps.h"
#include "esp_attr.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void synth_builtin_frame(float *dst, float m, int max_h_limit)
{
    int max_h = 1 + (int)(m * 28.0f);
    if (max_h > max_h_limit) max_h = max_h_limit;
    if (max_h < 1) max_h = 1;
    float peak = 1e-6f;

    for (int i = 0; i < P4_WT_FRAME_LEN; i++) {
        float ph = (2.0f * (float)M_PI * (float)i) / (float)P4_WT_FRAME_LEN;
        float s = 0.0f;
        for (int h = 1; h <= max_h; h++) {
            float amp = 1.0f / (float)h;
            if (m > 0.35f && m < 0.70f && (h & 1) == 0) amp *= (1.0f - (m - 0.35f) * 2.0f);
            if (m >= 0.65f) {
                float f1 = expf(-0.08f * (float)((h - 5) * (h - 5)));
                float f2 = expf(-0.05f * (float)((h - 13) * (h - 13)));
                amp = amp * 0.4f + (f1 + 0.7f * f2) * (m - 0.65f);
            }
            s += amp * sinf(ph * (float)h);
        }
        dst[i] = s;
        if (fabsf(s) > peak) peak = fabsf(s);
    }
    float inv = 0.92f / peak;
    for (int i = 0; i < P4_WT_FRAME_LEN; i++) dst[i] *= inv;
}

bool p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank)
{
    if (!bank) return false;
    memset(bank, 0, sizeof(*bank));
    const uint16_t nf = 16;
    const size_t level_floats = (size_t)nf * P4_WT_FRAME_LEN;

    /* Allocate 8-octave band-limited mipmap pyramid in PSRAM (8 * 16 * 2048 * 4 = 1.0 MB) */
    bank->mipmaps = (float *)heap_caps_calloc((size_t)P4_WT_MIP_LEVELS * level_floats, sizeof(float),
                                              MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bank->mipmaps) {
        /* Fallback to single-level allocation if PSRAM is tight */
        bank->frames = (float *)heap_caps_calloc(level_floats, sizeof(float),
                                                 MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!bank->frames) return false;
        bank->num_frames = nf;
        bank->num_mips = 1;
        bank->owns_mem = true;
        for (uint16_t f = 0; f < nf; f++) {
            synth_builtin_frame(&bank->frames[(size_t)f * P4_WT_FRAME_LEN],
                                (float)f / (float)(nf - 1u), 28);
        }
        return true;
    }

    bank->frames = bank->mipmaps;
    bank->num_frames = nf;
    bank->num_mips = P4_WT_MIP_LEVELS;
    bank->owns_mem = true;

    /* Harmonic cap per octave mip level (mip 0: up to 28 harmonics; mip 7: pure fundamental sine) */
    static const int k_mip_max_h[P4_WT_MIP_LEVELS] = { 28, 24, 16, 10, 6, 4, 2, 1 };
    for (int mip = 0; mip < P4_WT_MIP_LEVELS; mip++) {
        float *lvl = &bank->mipmaps[(size_t)mip * level_floats];
        for (uint16_t f = 0; f < nf; f++) {
            synth_builtin_frame(&lvl[(size_t)f * P4_WT_FRAME_LEN],
                                (float)f / (float)(nf - 1u), k_mip_max_h[mip]);
        }
    }
    return true;
}

bool p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path)
{
    if (!bank || !wav_path) return false;
    p4_wav_sample_t wav = {0};
    if (p4_sd_scan_wav_dir(wav_path, &wav, 1, 4 * 1024 * 1024) > 0 &&
        wav.loaded && wav.pcm && wav.num_frames >= P4_WT_FRAME_LEN) {
        p4_wt_bank_free(bank);
        bank->frames = wav.pcm;
        bank->mipmaps = NULL;
        bank->num_frames = (uint16_t)(wav.num_frames / P4_WT_FRAME_LEN);
        if (bank->num_frames > 256) bank->num_frames = 256;
        bank->num_mips = 1;
        bank->owns_mem = true;
        return true;
    }
    return false;
}

void p4_wt_bank_free(p4_wavetable_bank_t *bank)
{
    if (bank && bank->owns_mem) {
        if (bank->mipmaps) free(bank->mipmaps);
        else if (bank->frames) free(bank->frames);
    }
    if (bank) memset(bank, 0, sizeof(*bank));
}

void p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate)
{
    memset(osc, 0, sizeof(*osc));
    osc->bank = bank;
    osc->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
}

static inline IRAM_ATTR float sample_frame_lin(const float *frame, float ph01)
{
    float idx_f = ph01 * (float)P4_WT_FRAME_LEN;
    uint32_t i0 = (uint32_t)idx_f & (P4_WT_FRAME_LEN - 1u);
    uint32_t i1 = (i0 + 1u) & (P4_WT_FRAME_LEN - 1u);
    float frac = idx_f - (float)(int32_t)idx_f;
    if (frac < 0.0f) frac += 1.0f;
    return frame[i0] + frac * (frame[i1] - frame[i0]);
}

static inline IRAM_ATTR float wt_poly_blep(float t, float dt)
{
    if (dt <= 0.0f) return 0.0f;
    if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
    if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
    return 0.0f;
}

float IRAM_ATTR p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz)
{
    if (!osc || !osc->bank || !osc->bank->frames || osc->bank->num_frames == 0) return 0.0f;

    float dphi = freq_hz / osc->sr;
    if (dphi > 0.45f) dphi = 0.45f;
    if (dphi < 0.0f)  dphi = 0.0f;

    /* Select alias-free Nyquist mipmap octave from dphi (0 extra runtime FFT cost) */
    const float *base_lvl = osc->bank->frames;
    if (osc->bank->mipmaps && osc->bank->num_mips >= P4_WT_MIP_LEVELS) {
        int mip = 0;
        if      (dphi > 0.250f) mip = 7;
        else if (dphi > 0.125f) mip = 6;
        else if (dphi > 0.0625f) mip = 5;
        else if (dphi > 0.03125f) mip = 4;
        else if (dphi > 0.015625f) mip = 3;
        else if (dphi > 0.0078125f) mip = 2;
        else if (dphi > 0.00390625f) mip = 1;
        base_lvl = &osc->bank->mipmaps[(size_t)mip * (size_t)osc->bank->num_frames * P4_WT_FRAME_LEN];
    }

    float ph = osc->phase;
    float sync_blep = 0.0f;
    if (osc->warp_mode == P4_WT_WARP_BEND && osc->warp > 0.01f) {
        float k = 0.15f + 0.70f * osc->warp;
        ph = (ph < k) ? (0.5f * ph / k) : (0.5f + 0.5f * (ph - k) / (1.0f - k));
    } else if (osc->warp_mode == P4_WT_WARP_SYNC && osc->warp > 0.01f) {
        float ratio = 1.0f + osc->warp * 5.0f;
        float sph = ph * ratio;
        ph = sph - (float)(int32_t)sph;
        sync_blep = wt_poly_blep(osc->phase, dphi) * 0.25f;
    }

    float mf = osc->morph * (float)(osc->bank->num_frames - 1u);
    if (mf < 0.0f) mf = 0.0f;
    uint16_t f0 = (uint16_t)mf;
    uint16_t f1 = (f0 + 1u < osc->bank->num_frames) ? (f0 + 1u) : f0;
    float ffrac = mf - (float)f0;

    float s0 = sample_frame_lin(&base_lvl[(size_t)f0 * P4_WT_FRAME_LEN], ph);
    float s1 = sample_frame_lin(&base_lvl[(size_t)f1 * P4_WT_FRAME_LEN], ph);
    float out = s0 + ffrac * (s1 - s0) - sync_blep;

    /* 2x oversampled wavefolding suppresses odd-harmonic foldback aliasing */
    if (osc->warp_mode == P4_WT_WARP_FOLD && osc->warp > 0.01f) {
        float gain = 1.0f + osc->warp * 4.5f;
        float ph_mid = ph + 0.5f * dphi;
        if (ph_mid >= 1.0f) ph_mid -= 1.0f;
        float m0 = sample_frame_lin(&base_lvl[(size_t)f0 * P4_WT_FRAME_LEN], ph_mid);
        float m1 = sample_frame_lin(&base_lvl[(size_t)f1 * P4_WT_FRAME_LEN], ph_mid);
        float mid = m0 + ffrac * (m1 - m0);
        out = 0.5f * (p4_fast_sin_rad(out * gain) + p4_fast_sin_rad(mid * gain));
    }

    osc->phase += dphi;
    if (osc->phase >= 1.0f) osc->phase -= 1.0f;
    return out;
}
