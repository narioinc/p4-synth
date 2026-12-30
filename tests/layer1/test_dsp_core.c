#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_velocity.h"
#include "p4synth/p4_ringbuf.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_pitch.h"
#include "p4synth/p4_pitch_detect.h"
#include "p4synth/p4_physical.h"
#include "p4synth/p4_tuning.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); } \
} while (0)

static void test_fastmath(void)
{
    p4_fastmath_init();

    float max_sin_err = 0.0f;
    for (int i = 0; i < 4096; i++) {
        float t = (float)i / 4096.0f;
        float ref = sinf(t * 6.28318530718f);
        float got = p4_fast_sin_turns(t);
        float err = fabsf(got - ref);
        if (err > max_sin_err) max_sin_err = err;
    }
    CHECK(max_sin_err < 1.5e-4f, "p4_fast_sin_turns error < 1.5e-4");

    CHECK(fabsf(p4_fast_tanhf(0.0f)) < 1e-5f, "p4_fast_tanhf(0) == 0");
    CHECK(p4_fast_tanhf(10.0f) <= 1.001f && p4_fast_tanhf(10.0f) > 0.99f, "p4_fast_tanhf(+10) saturates near +1");
    CHECK(p4_fast_tanhf(-10.0f) >= -1.001f && p4_fast_tanhf(-10.0f) < -0.99f, "p4_fast_tanhf(-10) saturates near -1");

    float max_exp2_rel = 0.0f;
    for (float x = -4.0f; x <= 6.0f; x += 0.13f) {
        float ref = powf(2.0f, x);
        float got = p4_fast_exp2f(x);
        float rel = fabsf(got - ref) / ref;
        if (rel > max_exp2_rel) max_exp2_rel = rel;
    }
    CHECK(max_exp2_rel < 6e-3f, "p4_fast_exp2f relative error < 0.6% across 10 octaves");
}

static void test_velocity(void)
{
    p4_vel_tracker_t vt;
    p4_vel_init(&vt);
    CHECK(vt.curve == P4_VEL_CURVE_LINEAR, "default curve is LINEAR");
    CHECK(fabsf(p4_vel_apply_curve(0.5f, P4_VEL_CURVE_LINEAR) - 0.5f) < 1e-5f, "LINEAR 0.5 -> 0.5");
    CHECK(p4_vel_apply_curve(0.5f, P4_VEL_CURVE_SOFT) > 0.70f, "SOFT boosts mid-soft hits");
    CHECK(p4_vel_apply_curve(0.5f, P4_VEL_CURVE_HARD) < 0.30f, "HARD attenuates mid-soft hits");
    CHECK(fabsf(p4_vel_apply_curve(0.5f, P4_VEL_CURVE_SCURVE) - 0.5f) < 1e-5f, "S-CURVE symmetric at 0.5");
    CHECK(fabsf(p4_vel_apply_curve(0.1f, P4_VEL_CURVE_FIXED) - 1.0f) < 1e-5f, "FIXED always 1.0");

    /* Depth = 0% -> fixed full gain regardless of hit force */
    vt.depth = 0.0f;
    float g_fixed = p4_vel_process(&vt, 0.10f);
    CHECK(fabsf(g_fixed - 1.0f) < 1e-4f, "depth=0 produces full gain 1.0");
    CHECK(vt.last_midi == 13, "last_midi tracks 0.10*127 == 13");

    /* Depth = 100% -> soft hit stays >= min_gain, hard hit == 1.0 */
    vt.depth = 1.0f;
    float g_soft = p4_vel_process(&vt, 0.01f);
    float g_hard = p4_vel_process(&vt, 1.00f);
    CHECK(g_soft >= vt.min_gain && g_soft < 0.12f, "soft hit stays near min_gain floor");
    CHECK(fabsf(g_hard - 1.0f) < 1e-4f, "hard hit reaches 1.0");

    /* Timbre modulation & touch Y velocity */
    float dark   = p4_vel_modulate(0.5f, 0.1f, 0.6f);
    float bright = p4_vel_modulate(0.5f, 1.0f, 0.6f);
    CHECK(dark < 0.5f && bright > 0.5f, "vel_modulate darkens soft hits & brightens hard hits");
    CHECK(fabsf(p4_vel_from_touch_y(100, 100, 100, 0.25f) - 0.25f) < 1e-4f, "touch_y top -> min_vel");
    CHECK(fabsf(p4_vel_from_touch_y(200, 100, 100, 0.25f) - 1.00f) < 1e-4f, "touch_y bottom -> 1.0");
}

static void test_ringbuf(void)
{
    p4_event_queue_t q;
    p4_event_queue_init(&q);
    p4_event_t out;
    CHECK(!p4_event_queue_pop(&q, &out), "empty queue pop returns false");

    /* Fill to capacity (P4_EVENT_QUEUE_SIZE - 1) */
    for (uint16_t i = 0; i < P4_EVENT_QUEUE_SIZE - 1; i++) {
        p4_event_t ev = { .type = P4_EVT_NOTE_ON, .channel = 0, .id = i, .value = (float)i / 255.0f };
        CHECK(p4_event_queue_push(&q, &ev), "push within capacity succeeds");
    }
    p4_event_t extra = { .type = P4_EVT_NOTE_ON, .id = 999 };
    CHECK(!p4_event_queue_push(&q, &extra), "push when full returns false");

    /* Pop all in FIFO order */
    for (uint16_t i = 0; i < P4_EVENT_QUEUE_SIZE - 1; i++) {
        CHECK(p4_event_queue_pop(&q, &out) && out.id == i, "FIFO order preserved");
    }
    CHECK(!p4_event_queue_pop(&q, &out), "empty again after draining");
}

static void test_filters_and_reverb(void)
{
    /* ZDF Moog Ladder: lowpass must attenuate 10 kHz much more than 100 Hz */
    p4_moog_ladder_t moog;
    p4_moog_init(&moog, 48000.0f);
    p4_moog_set(&moog, 500.0f, 0.2f, 1.0f);

    float rms_lo = 0.0f, rms_hi = 0.0f;
    for (int i = 0; i < 2048; i++) {
        float y = p4_moog_process(&moog, sinf(2.0f * 3.14159265f * 100.0f * (float)i / 48000.0f));
        CHECK(isfinite(y), "moog low-freq sample finite");
        if (i >= 512) rms_lo += y * y;
    }
    p4_moog_init(&moog, 48000.0f);
    p4_moog_set(&moog, 500.0f, 0.2f, 1.0f);
    for (int i = 0; i < 2048; i++) {
        float y = p4_moog_process(&moog, sinf(2.0f * 3.14159265f * 10000.0f * (float)i / 48000.0f));
        CHECK(isfinite(y), "moog high-freq sample finite");
        if (i >= 512) rms_hi += y * y;
    }
    CHECK(rms_lo > rms_hi * 100.0f, "moog 500 Hz LP strongly attenuates 10 kHz vs 100 Hz");

    /* Cytomic SVF: HP passes 8 kHz and rejects DC */
    p4_cytomic_svf_t svf;
    p4_svf_init(&svf, 48000.0f);
    p4_svf_set(&svf, 1500.0f, 0.707f);
    float dc_out = 0.0f;
    for (int i = 0; i < 1024; i++) dc_out = p4_svf_process(&svf, 1.0f, P4_SVF_HP);
    CHECK(isfinite(dc_out) && fabsf(dc_out) < 0.02f, "SVF HP rejects DC");

    /* 4x4 Hadamard FDN Reverb: finite impulse response with non-zero wet tail */
    p4_fdn_reverb_t rev;
    CHECK(p4_fdn_reverb_init(&rev, 48000.0f), "FDN reverb init succeeds");
    p4_fdn_reverb_set(&rev, 0.7f, 0.4f, 0.5f);
    float bl[256] = {0}, br[256] = {0};
    bl[0] = 1.0f; br[0] = 1.0f;
    float tail_energy = 0.0f;
    for (int blk = 0; blk < 20; blk++) {
        p4_fdn_reverb_process_block(&rev, bl, br, 256);
        for (int i = 0; i < 256; i++) {
            CHECK(isfinite(bl[i]) && isfinite(br[i]), "reverb output finite");
            if (blk >= 4) tail_energy += bl[i] * bl[i] + br[i] * br[i];
        }
        memset(bl, 0, sizeof(bl));
        memset(br, 0, sizeof(br));
    }
    CHECK(tail_energy > 0.001f, "FDN reverb produces audible wet tail");
}

static void test_tuning(void)
{
    p4_tuning_t t;
    p4_tuning_init(&t);
    float a4 = p4_tuning_note_to_hz(&t, 69, 0.0f, 0);
    float a5 = p4_tuning_note_to_hz(&t, 81, 0.0f, 0);
    float a3 = p4_tuning_note_to_hz(&t, 57, 0.0f, 0);
    CHECK(fabsf(a4 - 440.0f) < 0.1f, "12-TET A4 == 440 Hz");
    CHECK(fabsf(a5 - 880.0f) < 0.2f, "12-TET A5 == 880 Hz");
    CHECK(fabsf(a3 - 220.0f) < 0.1f, "12-TET A3 == 220 Hz");

    /* Pure 5-limit Just Intonation perfect fifth (E5 / A4 == 3/2 == 660 Hz) */
    p4_tuning_load_preset(&t, P4_TUNE_JUST_5LIMIT);
    float fifth = p4_tuning_note_to_hz(&t, 76, 0.0f, 0);
    CHECK(fabsf(fifth - 660.0f) < 0.5f, "Just Intonation A4+7st == 660 Hz (pure 3:2)");
}

static void test_fx_and_pitch_optimizations(void)
{
    /* 1. Bitcrusher mid-tread quiet-tail invariant: noise < 1 LSB must stay dead-silent (zero +-1 LSB chatter) */
    p4_bitcrusher_t bc;
    p4_bitcrusher_init(&bc);
    p4_bitcrusher_set(&bc, 5.0f, 3, 1.0f); /* 5 bits => levels = 16, 1 LSB = 0.0625 */
    float ql[128], qr[128];
    for (int i = 0; i < 128; i++) {
        ql[i] = (i & 1) ? 0.015f : -0.015f; /* Well below 1/16 = 0.0625 */
        qr[i] = (i & 1) ? -0.020f : 0.020f;
    }
    p4_bitcrusher_process_block(&bc, ql, qr, 128);
    for (int i = 0; i < 128; i++) {
        CHECK(ql[i] == 0.0f && qr[i] == 0.0f, "bitcrusher mid-tread eliminates quiet-tail +-1 LSB chatter");
    }

    /* 2. Wavefolder, Phaser & Flanger IRAM fastmath stability & energy */
    p4_wavefolder_t wf;
    p4_wavefolder_init(&wf);
    p4_wavefolder_set(&wf, 3.5f, 0.1f, 0.8f);
    p4_phaser_t ph;
    p4_phaser_init(&ph, 48000.0f);
    p4_phaser_set(&ph, 1.2f, 0.7f, 0.5f, 0.8f);
    p4_flanger_t fl;
    p4_flanger_init(&fl, 48000.0f);
    p4_flanger_set(&fl, 0.8f, 2.5f, 0.5f, 0.8f);

    float al[256], ar[256];
    float energy = 0.0f;
    for (int i = 0; i < 256; i++) {
        float s = 0.5f * sinf(2.0f * 3.14159265f * 220.0f * (float)i / 48000.0f);
        al[i] = s; ar[i] = s;
    }
    p4_wavefolder_process_block(&wf, al, ar, 256);
    p4_phaser_process_block(&ph, al, ar, 256);
    p4_flanger_process_block(&fl, al, ar, 256);
    for (int i = 0; i < 256; i++) {
        CHECK(isfinite(al[i]) && isfinite(ar[i]), "wavefolder+phaser+flanger output finite");
        energy += al[i] * al[i] + ar[i] * ar[i];
    }
    CHECK(energy > 1.0f, "wavefolder+phaser+flanger produce healthy audio energy");

    /* 3. Pitch Shifter (+12 st shimmer & -12 st sub): complementary Hann crossfade stability */
    static p4_pitch_shifter_t ps;
    p4_pitch_init(&ps, 48000.0f);
    p4_pitch_set(&ps, 12.0f, 0.85f, 0.35f);
    float p_energy = 0.0f;
    for (int blk = 0; blk < 16; blk++) {
        for (int i = 0; i < 256; i++) {
            float t = (float)(blk * 256 + i) / 48000.0f;
            al[i] = 0.4f * sinf(2.0f * 3.14159265f * 196.0f * t);
            ar[i] = al[i];
        }
        p4_pitch_process_block(&ps, al, ar, 256);
        for (int i = 0; i < 256; i++) {
            CHECK(isfinite(al[i]) && isfinite(ar[i]) && fabsf(al[i]) <= 2.0f, "pitch shifter sample finite & bounded");
            if (blk >= 8) p_energy += al[i] * al[i];
        }
    }
    CHECK(p_energy > 2.0f, "pitch shifter +12st produces strong pitched output");
}

static void test_pitch_detect_and_physical(void)
{
    /* 1. YIN Pitch Tracker accuracy across A2 (110 Hz), A3 (220 Hz), A4 (440 Hz) + silence */
    static p4_pitch_detect_t pd;
    p4_pitch_detect_init(&pd, 48000.0f);

    const float test_hz[3] = { 110.0f, 220.0f, 440.0f };
    const uint8_t test_midi[3] = { 45, 57, 69 };
    float blk[128];

    for (int t = 0; t < 3; t++) {
        p4_pitch_detect_reset(&pd);
        for (int b = 0; b < 24; b++) {
            for (int i = 0; i < 128; i++) {
                float sec = (float)(b * 128 + i) / 48000.0f;
                blk[i] = 0.5f * sinf(2.0f * 3.14159265f * test_hz[t] * sec);
            }
            p4_pitch_detect_push(&pd, blk, 128);
        }
        p4_pitch_result_t r;
        p4_pitch_detect_get(&pd, &r);
        CHECK(r.voiced && r.confidence > 0.85f, "YIN detects clean sine as voiced with high confidence");
        CHECK(fabsf(r.freq_hz - test_hz[t]) < 1.5f, "YIN frequency accuracy < 1.5 Hz");
        CHECK(r.midi_note == test_midi[t], "YIN maps exact MIDI note");
    }

    /* Silence must gate unvoiced */
    memset(blk, 0, sizeof(blk));
    for (int b = 0; b < 24; b++) p4_pitch_detect_push(&pd, blk, 128);
    p4_pitch_result_t rs;
    p4_pitch_detect_get(&pd, &rs);
    CHECK(!rs.voiced, "YIN gates silence as unvoiced");

    /* 2. Physical Modeling Waveguides: Bowed String, Flute, Brass */
    const p4_phys_model_t models[3] = { P4_PHYS_BOWED_STRING, P4_PHYS_FLUTE, P4_PHYS_BRASS };
    for (int m = 0; m < 3; m++) {
        static p4_physical_voice_t v;
        p4_physical_init(&v, 48000.0f, models[m]);
        p4_physical_note_on(&v, 220.0f, 0.85f);
        float energy = 0.0f;
        for (int b = 0; b < 40; b++) {
            memset(blk, 0, sizeof(blk));
            p4_physical_render_add(&v, blk, 128);
            for (int i = 0; i < 128; i++) {
                CHECK(isfinite(blk[i]) && fabsf(blk[i]) <= 3.0f, "physical waveguide sample finite & bounded");
                if (b >= 10) energy += blk[i] * blk[i];
            }
        }
        CHECK(energy > 0.05f, "physical waveguide sustains audible acoustic oscillation");
        p4_physical_note_off(&v);
    }
}

int main(void)
{
    test_fastmath();
    test_velocity();
    test_ringbuf();
    test_filters_and_reverb();
    test_tuning();
    test_fx_and_pitch_optimizations();
    test_pitch_detect_and_physical();
    printf("test_dsp_core: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
