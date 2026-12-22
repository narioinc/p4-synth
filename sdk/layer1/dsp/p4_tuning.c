#include "p4synth/p4_tuning.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

void p4_tuning_init(p4_tuning_t *t)
{
    if (!t) return;
    memset(t, 0, sizeof(*t));
    t->base_midi_note = 69;
    t->base_freq_hz = 440.0f;
    for (int i = 0; i < 16; i++) {
        t->voice_drift_phase[i] = (float)i * 0.618034f * 6.283185f;
    }
    p4_tuning_load_preset(t, P4_TUNE_12TET);
}

void p4_tuning_load_preset(p4_tuning_t *t, p4_tuning_preset_t preset)
{
    if (!t) return;
    if (preset == P4_TUNE_JUST_5LIMIT) {
        static const float just[12] = {
            111.73f, 203.91f, 315.64f, 386.31f, 498.04f, 590.22f,
            701.96f, 813.69f, 884.36f, 996.09f, 1088.27f, 1200.0f
        };
        snprintf(t->name, sizeof(t->name), "5-Limit Just");
        t->num_degrees = 12;
        memcpy(t->cents, just, sizeof(just));
    } else if (preset == P4_TUNE_PYTHAGOREAN) {
        static const float pyth[12] = {
            90.22f, 203.91f, 294.13f, 407.82f, 498.04f, 611.73f,
            701.96f, 792.18f, 905.87f, 996.09f, 1109.78f, 1200.0f
        };
        snprintf(t->name, sizeof(t->name), "Pythagorean");
        t->num_degrees = 12;
        memcpy(t->cents, pyth, sizeof(pyth));
    } else if (preset == P4_TUNE_SHRUTI_22) {
        static const float shruti[22] = {
            90.22f, 111.73f, 182.40f, 203.91f, 294.13f, 315.64f, 386.31f, 407.82f,
            498.04f, 519.55f, 590.22f, 611.73f, 701.96f, 792.18f, 813.69f, 884.36f,
            905.87f, 996.09f, 1017.60f, 1088.27f, 1109.78f, 1200.0f
        };
        snprintf(t->name, sizeof(t->name), "22-Shruti Raga");
        t->num_degrees = 22;
        memcpy(t->cents, shruti, sizeof(shruti));
    } else if (preset == P4_TUNE_MAQAM_24) {
        snprintf(t->name, sizeof(t->name), "24-TET Maqam");
        t->num_degrees = 24;
        for (int i = 0; i < 24; i++) t->cents[i] = (float)(i + 1) * 50.0f;
    } else if (preset == P4_TUNE_BOHLEN_PIERCE) {
        snprintf(t->name, sizeof(t->name), "Bohlen-Pierce 13");
        t->num_degrees = 13;
        float tritave = 1200.0f * log2f(3.0f);
        for (int i = 0; i < 13; i++) t->cents[i] = tritave * ((float)(i + 1) / 13.0f);
    } else {
        snprintf(t->name, sizeof(t->name), "12-TET Equal");
        t->num_degrees = 12;
        for (int i = 0; i < 12; i++) t->cents[i] = (float)(i + 1) * 100.0f;
    }
}

bool p4_tuning_load_scl(p4_tuning_t *t, const char *scl_path)
{
    if (!t || !scl_path) return false;
    FILE *f = fopen(scl_path, "rb");
    if (!f) return false;

    char line[160];
    int state = 0; /* 0=desc, 1=count, 2=pitches */
    int expected = 0;
    int got = 0;
    float tmp[P4_TUNING_MAX_DEGREES];

    while (fgets(line, sizeof(line), f)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '!' || *p == '\r' || *p == '\n' || *p == '\0') continue;
        char *nl = strpbrk(p, "\r\n");
        if (nl) *nl = '\0';

        if (state == 0) {
            snprintf(t->name, sizeof(t->name), "%.47s", p);
            state = 1;
        } else if (state == 1) {
            expected = atoi(p);
            if (expected < 1 || expected > P4_TUNING_MAX_DEGREES) { fclose(f); return false; }
            state = 2;
        } else if (got < expected) {
            char *slash = strchr(p, '/');
            if (slash) {
                double num = atof(p);
                double den = atof(slash + 1);
                tmp[got++] = (num > 0.0 && den > 0.0) ? (float)(1200.0 * log2(num / den)) : 100.0f;
            } else if (strchr(p, '.')) {
                tmp[got++] = (float)atof(p);
            } else {
                double r = atof(p);
                tmp[got++] = (r > 0.0) ? (float)(1200.0 * log2(r)) : 100.0f;
            }
        }
    }
    fclose(f);
    if (got < 1) return false;
    t->num_degrees = (uint8_t)got;
    memcpy(t->cents, tmp, (size_t)got * sizeof(float));
    return true;
}

void p4_tuning_set_drift(p4_tuning_t *t, float drift_cents)
{
    if (!t) return;
    t->drift_cents = fmaxf(0.0f, fminf(drift_cents, 25.0f));
}

void p4_tuning_tick_drift(p4_tuning_t *t, float block_sec)
{
    if (!t || t->drift_cents <= 0.01f) return;
    for (int i = 0; i < 16; i++) {
        /* Distinct prime-ish slow drift rates (0.07..0.23 Hz) per voice */
        float rate = 0.07f + 0.011f * (float)i;
        t->voice_drift_phase[i] += 6.2831853f * rate * block_sec;
        if (t->voice_drift_phase[i] >= 6.2831853f) t->voice_drift_phase[i] -= 6.2831853f;
    }
}

float p4_tuning_note_to_hz(const p4_tuning_t *t, uint8_t midi_note, float bend_semi, uint8_t voice_idx)
{
    if (!t || t->num_degrees == 0) {
        return 440.0f * powf(2.0f, ((float)midi_note - 69.0f + bend_semi) / 12.0f);
    }
    int rel = (int)midi_note - (int)t->base_midi_note;
    int deg = (int)t->num_degrees;
    int oct = (rel >= 0) ? (rel / deg) : ((rel - deg + 1) / deg);
    int step = rel - oct * deg;

    float period_cents = t->cents[deg - 1];
    float step_cents = (step == 0) ? 0.0f : t->cents[step - 1];
    float total_cents = (float)oct * period_cents + step_cents + bend_semi * 100.0f;

    if (t->drift_cents > 0.01f) {
        total_cents += sinf(t->voice_drift_phase[voice_idx & 15u]) * t->drift_cents;
    }
    return t->base_freq_hz * powf(2.0f, total_cents / 1200.0f);
}
