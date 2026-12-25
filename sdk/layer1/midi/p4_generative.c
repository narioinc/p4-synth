#include "p4synth/p4_generative.h"
#include <string.h>

static inline float xorshift_f(uint32_t *state)
{
    uint32_t x = *state;
    if (x == 0) x = 0x12345678U;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return (float)(x & 0x00FFFFFFU) * (1.0f / 16777216.0f);
}

uint64_t p4_gen_euclidean(uint8_t pulses, uint8_t steps, uint8_t rotation)
{
    if (steps == 0) return 0ULL;
    if (steps > P4_GEN_MAX_STEPS) steps = P4_GEN_MAX_STEPS;
    if (pulses == 0) return 0ULL;
    if (pulses >= steps) {
        return (steps == 64) ? ~0ULL : ((1ULL << steps) - 1ULL);
    }

    /* Bresenham / Bjorklund exact even-distribution formulation */
    uint64_t mask = 0ULL;
    uint32_t bucket = 0;
    for (uint8_t i = 0; i < steps; i++) {
        bucket += pulses;
        if (bucket >= steps) {
            bucket -= steps;
            uint8_t pos = (uint8_t)((i + rotation) % steps);
            mask |= (1ULL << pos);
        }
    }
    return mask;
}

void p4_euclid_track_init(p4_euclid_track_t *t, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t divider)
{
    if (!t) return;
    memset(t, 0, sizeof(*t));
    if (steps < 1) steps = 1;
    if (steps > P4_GEN_MAX_STEPS) steps = P4_GEN_MAX_STEPS;
    if (divider < 1) divider = 1;
    t->length  = steps;
    t->divider = divider;
    t->pattern = p4_gen_euclidean(pulses, steps, rotation);
}

bool p4_euclid_track_tick(p4_euclid_track_t *t)
{
    if (!t || t->length == 0) return false;
    bool trig = false;
    if (t->counter == 0) {
        trig = (t->pattern & (1ULL << t->step)) != 0ULL;
        t->step = (uint8_t)((t->step + 1U) % t->length);
    }
    t->counter = (uint8_t)((t->counter + 1U) % t->divider);
    return trig;
}

void p4_turing_init(p4_turing_t *tm, uint32_t seed, uint8_t length, uint8_t root_note, uint16_t scale_mask)
{
    if (!tm) return;
    memset(tm, 0, sizeof(*tm));
    if (seed == 0) seed = 0xCAFEBABEU;
    if (length < 2) length = 2;
    if (length > 16) length = 16;
    if (scale_mask == 0) scale_mask = 0x05AD; /* Natural minor default */
    tm->rng_state   = seed;
    tm->reg         = (uint16_t)(seed & 0xFFFFU);
    if (tm->reg == 0) tm->reg = 0xACE1U;
    tm->length      = length;
    tm->lock_prob   = 0.15f;
    tm->root_note   = root_note;
    tm->scale_mask  = scale_mask;
    tm->octave_span = 2;
}

uint8_t p4_turing_step(p4_turing_t *tm)
{
    if (!tm) return 60;
    uint8_t bit_pos = (uint8_t)(tm->length - 1U);
    uint16_t fb_bit = (tm->reg >> bit_pos) & 1U;

    /* Probability of flipping the recycled bit (0.0=locked, 0.5=random, 1.0=always invert) */
    if (xorshift_f(&tm->rng_state) < tm->lock_prob) {
        fb_bit ^= 1U;
    }

    uint16_t mask = (tm->length == 16) ? 0xFFFFU : (uint16_t)((1U << tm->length) - 1U);
    tm->reg = (uint16_t)(((tm->reg << 1) | fb_bit) & mask);

    /* Quantize top 8 bits of register into active scale degrees */
    uint8_t degrees[12];
    uint8_t n_deg = 0;
    for (uint8_t s = 0; s < 12; s++) {
        if (tm->scale_mask & (1U << s)) {
            degrees[n_deg++] = s;
        }
    }
    if (n_deg == 0) return tm->root_note;

    uint8_t span = (tm->octave_span < 1) ? 1 : ((tm->octave_span > 4) ? 4 : tm->octave_span);
    uint16_t total_notes = (uint16_t)n_deg * (uint16_t)span;
    uint16_t idx = (uint16_t)((((uint32_t)(tm->reg & 0xFFU)) * total_notes) >> 8);
    int note = (int)tm->root_note + (int)(idx / n_deg) * 12 + (int)degrees[idx % n_deg];
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    return (uint8_t)note;
}

float p4_turing_cv(const p4_turing_t *tm)
{
    if (!tm) return 0.0f;
    return (float)(tm->reg & 0xFFU) * (1.0f / 255.0f);
}
