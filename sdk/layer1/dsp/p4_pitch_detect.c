#include "p4synth/p4_pitch_detect.h"
#include "p4synth/p4_fastmath.h"

#include <string.h>
#include <math.h>
#include "esp_attr.h"

void p4_pitch_detect_init(p4_pitch_detect_t *pd, float sample_rate)
{
    if (!pd) return;
    memset(pd, 0, sizeof(*pd));
    pd->sample_rate   = (sample_rate > 1000.0f) ? sample_rate : 48000.0f;
    pd->yin_threshold = 0.15f;
    pd->gate_rms      = 0.012f;
    pd->min_hz        = 75.0f;
    pd->max_hz        = 1400.0f;
    pd->hop_samples   = 128;
}

void p4_pitch_detect_config(p4_pitch_detect_t *pd, float min_hz, float max_hz,
                            float yin_threshold, float gate_rms)
{
    if (!pd) return;
    if (min_hz < 65.0f)   min_hz = 65.0f;
    if (max_hz > 1600.0f) max_hz = 1600.0f;
    if (max_hz <= min_hz + 10.0f) max_hz = min_hz + 10.0f;
    if (yin_threshold < 0.05f) yin_threshold = 0.05f;
    if (yin_threshold > 0.40f) yin_threshold = 0.40f;
    if (gate_rms < 0.001f) gate_rms = 0.001f;
    if (gate_rms > 0.25f)  gate_rms = 0.25f;
    pd->min_hz        = min_hz;
    pd->max_hz        = max_hz;
    pd->yin_threshold = yin_threshold;
    pd->gate_rms      = gate_rms;
}

void p4_pitch_detect_reset(p4_pitch_detect_t *pd)
{
    if (!pd) return;
    memset(pd->ring, 0, sizeof(pd->ring));
    memset(&pd->last, 0, sizeof(pd->last));
    pd->lp_state = 0.0f;
    pd->decim_toggle = 0;
    pd->wr = 0;
    pd->hop_cnt = 0;
}

uint8_t p4_pitch_hz_to_midi(float freq_hz, float *out_cents_err)
{
    if (freq_hz <= 8.0f || !isfinite(freq_hz)) {
        if (out_cents_err) *out_cents_err = 0.0f;
        return 0;
    }
    float fnote = 69.0f + 12.0f * log2f(freq_hz * (1.0f / 440.0f));
    int nearest = (int)floorf(fnote + 0.5f);
    if (nearest < 0)   nearest = 0;
    if (nearest > 127) nearest = 127;
    if (out_cents_err) {
        *out_cents_err = (fnote - (float)nearest) * 100.0f;
    }
    return (uint8_t)nearest;
}

static void IRAM_ATTR run_yin_analysis(p4_pitch_detect_t *pd)
{
    const float eff_sr = pd->sample_rate * 0.5f; /* 2x decimated rate (24 kHz @ 48 kHz) */
    uint32_t tau_min = (uint32_t)(eff_sr / pd->max_hz);
    uint32_t tau_max = (uint32_t)(eff_sr / pd->min_hz);
    if (tau_min < P4_YIN_MIN_TAU) tau_min = P4_YIN_MIN_TAU;
    if (tau_max > P4_YIN_MAX_TAU) tau_max = P4_YIN_MAX_TAU;
    if (tau_min >= tau_max) return;

    /* Copy contiguous window [oldest .. newest] of size W + tau_max for fast inner loop */
    const uint32_t need = P4_YIN_WIN_LEN + tau_max;
    float win[P4_YIN_WIN_LEN + P4_YIN_MAX_TAU];
    uint32_t start = (pd->wr + P4_YIN_BUF_LEN - need) % P4_YIN_BUF_LEN;

    float sum_sq = 0.0f;
    for (uint32_t i = 0; i < need; i++) {
        uint32_t idx = start + i;
        if (idx >= P4_YIN_BUF_LEN) idx -= P4_YIN_BUF_LEN;
        float s = pd->ring[idx];
        win[i] = s;
        if (i < P4_YIN_WIN_LEN) sum_sq += s * s;
    }

    float rms = sqrtf(sum_sq * (1.0f / (float)P4_YIN_WIN_LEN));
    pd->last.rms = rms;
    if (rms < pd->gate_rms) {
        pd->last.voiced = false;
        pd->last.confidence = 0.0f;
        pd->last.freq_hz = 0.0f;
        pd->last.midi_note = 0;
        pd->last.cents_err = 0.0f;
        return;
    }

    /* Step 1 & 2: Difference function d(tau) + Cumulative Mean Normalized Difference d'(tau) */
    pd->cmndf[0] = 1.0f;
    float running_sum = 0.0f;
    for (uint32_t tau = 1; tau <= tau_max; tau++) {
        float diff_sum = 0.0f;
        for (uint32_t j = 0; j < P4_YIN_WIN_LEN; j++) {
            float d = win[j] - win[j + tau];
            diff_sum += d * d;
        }
        running_sum += diff_sum;
        pd->cmndf[tau] = (running_sum > 1e-12f) ? (diff_sum * (float)tau / running_sum) : 1.0f;
    }

    /* Step 3: Absolute threshold — pick first local minimum below yin_threshold */
    uint32_t best_tau = 0;
    float best_val = 1.0f;
    for (uint32_t tau = tau_min; tau < tau_max; tau++) {
        if (pd->cmndf[tau] < pd->yin_threshold) {
            while (tau + 1 < tau_max && pd->cmndf[tau + 1] < pd->cmndf[tau]) {
                tau++;
            }
            best_tau = tau;
            best_val = pd->cmndf[tau];
            break;
        }
    }

    /* Fallback to global minimum in range if periodicity is moderate (< 0.38) */
    if (best_tau == 0) {
        for (uint32_t tau = tau_min; tau < tau_max; tau++) {
            if (pd->cmndf[tau] < best_val) {
                best_val = pd->cmndf[tau];
                best_tau = tau;
            }
        }
        if (best_val > 0.38f) {
            pd->last.voiced = false;
            pd->last.confidence = 1.0f - best_val;
            return;
        }
    }

    /* Step 4: Parabolic interpolation around best_tau for < 0.5 cent accuracy */
    float better_tau = (float)best_tau;
    if (best_tau > 1 && best_tau < tau_max) {
        float s0 = pd->cmndf[best_tau - 1];
        float s1 = pd->cmndf[best_tau];
        float s2 = pd->cmndf[best_tau + 1];
        float denom = 2.0f * (2.0f * s1 - s2 - s0);
        if (fabsf(denom) > 1e-9f) {
            float delta = (s2 - s0) / denom;
            if (delta > -1.0f && delta < 1.0f) {
                better_tau += delta;
            }
        }
    }

    float hz = eff_sr / better_tau;
    pd->last.freq_hz    = hz;
    pd->last.confidence = 1.0f - best_val;
    if (pd->last.confidence < 0.0f) pd->last.confidence = 0.0f;
    pd->last.voiced     = true;
    pd->last.midi_note  = p4_pitch_hz_to_midi(hz, &pd->last.cents_err);
}

bool IRAM_ATTR p4_pitch_detect_push(p4_pitch_detect_t *pd, const float *mono, size_t frames)
{
    if (!pd || !mono || frames == 0) return false;
    bool updated = false;

    for (size_t i = 0; i < frames; i++) {
        /* Anti-alias 1-pole LPF (~5.5 kHz @ 48 kHz) before 2x decimation */
        pd->lp_state = p4_fast_scrub(pd->lp_state + 0.45f * (mono[i] - pd->lp_state));
        pd->decim_toggle ^= 1u;
        if (pd->decim_toggle == 0) {
            pd->ring[pd->wr] = pd->lp_state;
            if (++pd->wr >= P4_YIN_BUF_LEN) pd->wr = 0;
            if (++pd->hop_cnt >= pd->hop_samples) {
                pd->hop_cnt = 0;
                run_yin_analysis(pd);
                updated = true;
            }
        }
    }
    return updated;
}

void p4_pitch_detect_get(const p4_pitch_detect_t *pd, p4_pitch_result_t *out)
{
    if (!pd || !out) return;
    *out = pd->last;
}
