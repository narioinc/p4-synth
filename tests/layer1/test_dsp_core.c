#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_velocity.h"
#include "p4synth/p4_ringbuf.h"
#include "p4synth/p4_fx.h"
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

int main(void)
{
    test_fastmath();
    test_velocity();
    test_ringbuf();
    test_filters_and_reverb();
    test_tuning();
    printf("test_dsp_core: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
