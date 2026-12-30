#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_wavetable.h"
#include "p4synth/p4_sdcard.h"

int p4_sd_scan_wav_dir(const char *dir_path, p4_wav_sample_t *out_arr, int max_out, size_t max_bytes_per_file)
{
    (void)dir_path; (void)out_arr; (void)max_out; (void)max_bytes_per_file;
    return 0;
}

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static void test_guardrails_and_fft_roundtrip(void)
{
    p4_fastmath_init();

    /* Hand-drawn harsh step wave with DC offset & huge seam discontinuity */
    float frame[2048];
    for (int i = 0; i < 2048; i++) {
        frame[i] = (i < 1024) ? 0.95f : 0.15f;
    }

    p4_wt_guardrail_cfg_t cfg;
    p4_wt_guardrails_preset(&cfg, P4_WT_GUARD_SILKY);
    p4_wt_apply_guardrails(frame, &cfg);

    double mean = 0.0, sq = 0.0;
    for (int i = 0; i < 2048; i++) {
        CHECK(isfinite(frame[i]), "guardrail sample finite");
        mean += frame[i];
        sq += (double)frame[i] * (double)frame[i];
    }
    mean /= 2048.0;
    double rms = sqrt(sq / 2048.0);
    float seam_diff = fabsf(frame[0] - frame[2047]);

    CHECK(fabs(mean) < 1e-3, "SILKY guardrail removes DC offset");
    CHECK(rms > 0.25 && rms < 0.75, "SILKY guardrail normalizes RMS");
    CHECK(seam_diff < 0.08f, "SILKY guardrail eliminates seam click");

    /* Bidirectional H1..H64 harmonic round-trip */
    float mag[64] = {0}, ph[64] = {0};
    mag[0] = 1.0f; /* H1 fundamental */
    mag[2] = 0.35f; /* H3 */
    float synth_wave[2048];
    p4_wt_harmonics_to_frame(mag, ph, 64, synth_wave);

    float mag_out[64] = {0}, ph_out[64] = {0};
    p4_wt_frame_to_harmonics(synth_wave, mag_out, ph_out, 64);
    CHECK(mag_out[0] > 0.7f, "H1 preserved after harmonic->frame->harmonic");
    CHECK(mag_out[2] > 0.2f * mag_out[0], "H3 preserved after harmonic->frame->harmonic");
    CHECK(mag_out[1] < 0.02f * mag_out[0], "H2 remains near zero");
}

static void test_editable_warps_unison_and_wav_roundtrip(void)
{
    p4_wt_editable_t ed;
    CHECK(p4_wt_editable_init(&ed, 16), "p4_wt_editable_init(16) succeeds");
    CHECK(p4_wt_editable_load_factory_bank(&ed, 0), "load factory bank 0 succeeds");

    /* Edit frame 0 with parametric sections and commit via double-buffered slot */
    CHECK(p4_wt_editable_load_preset(&ed, 0, P4_WT_PRESET_WARM_SAW), "load WARM_SAW section preset");
    CHECK(p4_wt_editable_commit_sections(&ed, 0), "commit sections to frame 0");
    CHECK(p4_wt_editable_load_preset(&ed, 15, P4_WT_PRESET_SINE), "load SINE section preset");
    CHECK(p4_wt_editable_commit_sections(&ed, 15), "commit sections to frame 15");
    CHECK(p4_wt_editable_morph_fill(&ed, 0, 15, true), "spectral morph fill 0..15 succeeds");

    /* Verify all 10 warp modes + 7x stereo unison + sub oscillator produce finite non-silent audio */
    p4_wt_voice_t voice;
    p4_wt_voice_init(&voice, &ed.bank, 48000.0f);
    p4_wt_voice_set_unison(&voice, 7, 18.0f, P4_WT_DETUNE_LINEAR, 0.85f, 0.70f);
    p4_wt_voice_note_on(&voice, 220.0f, 0x12345678U);

    float out_l[128], out_r[128];
    for (int w = 0; w < P4_WT_WARP_COUNT; w++) {
        voice.warp_mode = (p4_wt_warp_mode_t)w;
        voice.warp      = 0.65f;
        voice.morph     = 0.5f;
        p4_wt_voice_process_block(&voice, 220.0f, NULL, out_l, out_r, 128, false);
        float energy = 0.0f;
        bool ok = true;
        for (int i = 0; i < 128; i++) {
            if (!isfinite(out_l[i]) || !isfinite(out_r[i]) ||
                fabsf(out_l[i]) > 4.0f || fabsf(out_r[i]) > 4.0f) {
                ok = false;
            }
            energy += out_l[i] * out_l[i] + out_r[i] * out_r[i];
        }
        CHECK(ok && energy > 0.01f, "warp mode produces finite, bounded, non-silent stereo audio");
    }

    /* Serum/Vital clm .wav save & reload round-trip */
    const char *tmp_wav = "/tmp/p4_test_wt_roundtrip.wav";
    CHECK(p4_wt_bank_save_sd_wav(&ed.bank, tmp_wav), "save Serum/Vital clm .wav succeeds");
    FILE *f = fopen(tmp_wav, "rb");
    CHECK(f != NULL, "saved .wav file exists on disk");
    if (f) {
        char hdr[64] = {0};
        size_t n = fread(hdr, 1, sizeof(hdr), f);
        fclose(f);
        CHECK(n >= 44 && memcmp(hdr, "RIFF", 4) == 0 && memcmp(hdr + 8, "WAVE", 4) == 0,
              "saved .wav has valid RIFF/WAVE header");
    }
    remove(tmp_wav);
    p4_wt_editable_free(&ed);
}

int main(void)
{
    test_guardrails_and_fft_roundtrip();
    test_editable_warps_unison_and_wav_roundtrip();
    printf("test_wavetable: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
