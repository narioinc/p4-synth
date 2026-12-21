#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_sdcard.h"

#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "esp_heap_caps.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

bool p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank)
{
    if (!bank) return false;
    memset(bank, 0, sizeof(*bank));
    const uint16_t nf = 16;
    bank->frames = (float *)heap_caps_calloc((size_t)nf * P4_WT_FRAME_LEN, sizeof(float),
                                             MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bank->frames) return false;
    bank->num_frames = nf;
    bank->owns_mem = true;

    for (uint16_t f = 0; f < nf; f++) {
        float *dst = &bank->frames[(size_t)f * P4_WT_FRAME_LEN];
        float m = (float)f / (float)(nf - 1u);
        int max_h = 1 + (int)(m * 28.0f);
        float peak = 1e-6f;

        for (int i = 0; i < P4_WT_FRAME_LEN; i++) {
            float ph = (2.0f * (float)M_PI * (float)i) / (float)P4_WT_FRAME_LEN;
            float s = 0.0f;
            for (int h = 1; h <= max_h; h++) {
                float amp = 1.0f / (float)h;
                /* Morph harmonic weights from pure sine -> saw -> formant -> bell */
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
    return true;
}

bool p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path)
{
    if (!bank || !wav_path) return false;
    p4_wav_sample_t wav = {0};
    /* Try scanning parent dir or direct file via p4_sd_scan_wav_dir */
    if (p4_sd_scan_wav_dir(wav_path, &wav, 1, 4 * 1024 * 1024) > 0 &&
        wav.loaded && wav.pcm && wav.num_frames >= P4_WT_FRAME_LEN) {
        p4_wt_bank_free(bank);
        bank->frames = wav.pcm;
        bank->num_frames = (uint16_t)(wav.num_frames / P4_WT_FRAME_LEN);
        if (bank->num_frames > 256) bank->num_frames = 256;
        bank->owns_mem = true;
        return true;
    }
    return false;
}

void p4_wt_bank_free(p4_wavetable_bank_t *bank)
{
    if (bank && bank->owns_mem && bank->frames) {
        free(bank->frames);
    }
    if (bank) memset(bank, 0, sizeof(*bank));
}

void p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate)
{
    memset(osc, 0, sizeof(*osc));
    osc->bank = bank;
    osc->sr = sample_rate > 0.0f ? sample_rate : 48000.0f;
}

static inline float sample_frame_lin(const float *frame, float ph01)
{
    float idx_f = ph01 * (float)P4_WT_FRAME_LEN;
    uint32_t i0 = (uint32_t)idx_f & (P4_WT_FRAME_LEN - 1u);
    uint32_t i1 = (i0 + 1u) & (P4_WT_FRAME_LEN - 1u);
    float frac = idx_f - floorf(idx_f);
    return frame[i0] + frac * (frame[i1] - frame[i0]);
}

float p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz)
{
    if (!osc || !osc->bank || !osc->bank->frames || osc->bank->num_frames == 0) return 0.0f;

    float dphi = freq_hz / osc->sr;
    if (dphi > 0.45f) dphi = 0.45f;
    if (dphi < 0.0f)  dphi = 0.0f;

    float ph = osc->phase;
    if (osc->warp_mode == P4_WT_WARP_BEND && osc->warp > 0.01f) {
        float k = 0.15f + 0.70f * osc->warp;
        ph = (ph < k) ? (0.5f * ph / k) : (0.5f + 0.5f * (ph - k) / (1.0f - k));
    } else if (osc->warp_mode == P4_WT_WARP_SYNC && osc->warp > 0.01f) {
        ph = ph * (1.0f + osc->warp * 5.0f);
        ph -= floorf(ph);
    }

    float mf = osc->morph * (float)(osc->bank->num_frames - 1u);
    if (mf < 0.0f) mf = 0.0f;
    uint16_t f0 = (uint16_t)mf;
    uint16_t f1 = (f0 + 1u < osc->bank->num_frames) ? (f0 + 1u) : f0;
    float ffrac = mf - (float)f0;

    float s0 = sample_frame_lin(&osc->bank->frames[(size_t)f0 * P4_WT_FRAME_LEN], ph);
    float s1 = sample_frame_lin(&osc->bank->frames[(size_t)f1 * P4_WT_FRAME_LEN], ph);
    float out = s0 + ffrac * (s1 - s0);

    if (osc->warp_mode == P4_WT_WARP_FOLD && osc->warp > 0.01f) {
        out = sinf(out * (1.0f + osc->warp * 4.5f));
    }

    osc->phase += dphi;
    if (osc->phase >= 1.0f) osc->phase -= 1.0f;
    return out;
}
