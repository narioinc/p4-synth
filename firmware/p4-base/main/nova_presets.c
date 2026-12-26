#include "nova_presets.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ============================================================================
 * TRACK 0: 16 Classic VA / Analog / Acid / Poly Synth Engines
 * ============================================================================ */
const nova_va_preset_t g_nova_va_presets[NOVA_NUM_VOICES] = {
    /* 00 */ { "Poly-6X Warm",    NOVA_VA_DUAL_SAW_SUB, 0.40f, 1.0f, 1.15f, 0.65f, 0.42f, 0.62f, 0.35f, 0.02f, 0.30f, 0.45f, 0.32f },
    /* 01 */ { "V-Bass Trio",     NOVA_VA_UNISON_3SAW,  0.55f, 1.6f, 1.55f, 0.85f, 0.55f, 0.52f, 0.58f, 0.01f, 0.24f, 0.28f, 0.16f },
    /* 02 */ { "V-Keys Poly",     NOVA_VA_WARM_BRASS,   0.25f, 1.2f, 1.20f, 0.55f, 0.48f, 0.68f, 0.32f, 0.04f, 0.35f, 0.55f, 0.38f },
    /* 03 */ { "MS-2K Scream",    NOVA_VA_ACID_DRIVE,   0.45f, 0.8f, 2.10f, 0.90f, 0.35f, 0.56f, 0.78f, 0.01f, 0.22f, 0.32f, 0.18f },
    /* 04 */ { "Mini-Log Saw",    NOVA_VA_DUAL_SAW_SUB, 0.30f, 1.1f, 1.25f, 0.72f, 0.38f, 0.74f, 0.40f, 0.01f, 0.28f, 0.48f, 0.28f },
    /* 05 */ { "J-106 Chorus",    NOVA_VA_PWM_SUB,      0.65f, 1.4f, 1.10f, 0.35f, 0.52f, 0.66f, 0.28f, 0.03f, 0.36f, 0.62f, 0.42f },
    /* 06 */ { "Acid-33 Sq",      NOVA_VA_ACID_DRIVE,   0.15f, 0.3f, 2.30f, 0.95f, 0.15f, 0.48f, 0.86f, 0.00f, 0.18f, 0.12f, 0.10f },
    /* 07 */ { "Model-D Fat",     NOVA_VA_UNISON_3SAW,  0.60f, 1.3f, 1.65f, 0.80f, 0.45f, 0.58f, 0.45f, 0.01f, 0.32f, 0.55f, 0.24f },
    /* 08 */ { "P5-Brass",        NOVA_VA_WARM_BRASS,   0.20f, 1.5f, 1.25f, 0.70f, 0.60f, 0.76f, 0.30f, 0.06f, 0.38f, 0.65f, 0.34f },
    /* 09 */ { "OB-8X Wide",      NOVA_VA_WARM_BRASS,   0.35f, 2.1f, 1.15f, 0.65f, 0.75f, 0.70f, 0.22f, 0.12f, 0.45f, 0.72f, 0.55f },
    /* 10 */ { "S-101 Pluck",     NOVA_VA_PWM_SUB,      0.70f, 0.5f, 1.35f, 0.25f, 0.20f, 0.64f, 0.48f, 0.00f, 0.16f, 0.10f, 0.14f },
    /* 11 */ { "J8-Strings",      NOVA_VA_WARM_BRASS,   0.25f, 1.9f, 1.05f, 0.60f, 0.68f, 0.78f, 0.16f, 0.24f, 0.50f, 0.80f, 0.65f },
    /* 12 */ { "Ody-2600 Sync",   NOVA_VA_ACID_DRIVE,   0.50f, 1.1f, 1.80f, 0.40f, 0.40f, 0.62f, 0.62f, 0.01f, 0.20f, 0.38f, 0.18f },
    /* 13 */ { "Micro-K Lead",    NOVA_VA_UNISON_3SAW,  0.20f, 2.4f, 1.50f, 0.88f, 0.82f, 0.84f, 0.36f, 0.01f, 0.26f, 0.68f, 0.26f },
    /* 14 */ { "Mono-Tron",       NOVA_VA_ACID_DRIVE,   0.30f, 0.6f, 2.40f, 0.82f, 0.30f, 0.46f, 0.84f, 0.01f, 0.28f, 0.40f, 0.22f },
    /* 15 */ { "Sub-88 Low",      NOVA_VA_PURE_SUB,     0.95f, 0.2f, 1.45f, 0.15f, 0.10f, 0.42f, 0.18f, 0.00f, 0.42f, 0.35f, 0.28f },
};

/* ============================================================================
 * TRACK 1: 16 Classic FM / Digital Synth Engines
 * ============================================================================ */
const nova_fm_preset_t g_nova_fm_presets[NOVA_NUM_VOICES] = {
    /* 00 */ { "V-FM Crystal",    NOVA_FM_ALGO_STACK,    3.50f, 7.00f, 0.35f, 0.99982f, 0.30f, 0.48f, 0.88f, 0.15f, 0.01f, 0.38f, 0.22f, 0.52f },
    /* 01 */ { "DX-700 Tine",     NOVA_FM_ALGO_PARALLEL, 1.00f, 14.0f, 0.20f, 0.99972f, 0.25f, 0.38f, 0.85f, 0.12f, 0.01f, 0.44f, 0.32f, 0.46f },
    /* 02 */ { "TX-81 SolidBs",   NOVA_FM_ALGO_STACK,    0.50f, 1.00f, 0.85f, 0.99955f, 0.60f, 0.72f, 0.72f, 0.22f, 0.00f, 0.22f, 0.24f, 0.16f },
    /* 03 */ { "Op-6X Shimmer",   NOVA_FM_ALGO_PARALLEL, 2.00f, 3.01f, 0.45f, 0.99994f, 0.45f, 0.52f, 0.82f, 0.18f, 0.18f, 0.55f, 0.74f, 0.68f },
    /* 04 */ { "M-One Organ",     NOVA_FM_ALGO_PARALLEL, 2.00f, 4.00f, 0.30f, 0.99940f, 0.50f, 0.58f, 0.80f, 0.15f, 0.00f, 0.18f, 0.52f, 0.14f },
    /* 05 */ { "M-One HousePn",   NOVA_FM_ALGO_PARALLEL, 1.00f, 3.00f, 0.55f, 0.99965f, 0.40f, 0.62f, 0.90f, 0.12f, 0.00f, 0.36f, 0.26f, 0.30f },
    /* 06 */ { "FM-Marimba",      NOVA_FM_ALGO_STACK,    4.00f, 1.00f, 0.15f, 0.99925f, 0.20f, 0.42f, 0.84f, 0.14f, 0.00f, 0.16f, 0.04f, 0.18f },
    /* 07 */ { "FB-01 Horn",      NOVA_FM_ALGO_STACK,    1.00f, 2.00f, 0.75f, 0.99988f, 0.55f, 0.68f, 0.86f, 0.20f, 0.05f, 0.32f, 0.64f, 0.28f },
    /* 08 */ { "V-FM Koto",       NOVA_FM_ALGO_STACK,    2.00f, 5.00f, 0.40f, 0.99935f, 0.35f, 0.56f, 0.88f, 0.16f, 0.00f, 0.18f, 0.08f, 0.22f },
    /* 09 */ { "Vox-Digi Pad",    NOVA_FM_ALGO_PARALLEL, 3.00f, 5.02f, 0.35f, 0.99995f, 0.50f, 0.44f, 0.78f, 0.25f, 0.16f, 0.48f, 0.76f, 0.60f },
    /* 10 */ { "FM-Clav Bite",    NOVA_FM_ALGO_STACK,    2.00f, 6.00f, 0.80f, 0.99942f, 0.65f, 0.66f, 0.92f, 0.24f, 0.00f, 0.20f, 0.18f, 0.12f },
    /* 11 */ { "Pan-Steel",       NOVA_FM_ALGO_METALLIC, 2.41f, 4.82f, 0.45f, 0.99950f, 0.42f, 0.54f, 0.90f, 0.18f, 0.00f, 0.24f, 0.12f, 0.28f },
    /* 12 */ { "Cathedral Bl",    NOVA_FM_ALGO_METALLIC, 1.414f,2.756f,0.30f, 0.99990f, 0.38f, 0.60f, 0.94f, 0.12f, 0.00f, 0.65f, 0.18f, 0.75f },
    /* 13 */ { "FM-Acid 4Op",     NOVA_FM_ALGO_METALLIC, 1.00f, 3.50f, 1.10f, 0.99945f, 0.80f, 0.82f, 0.76f, 0.48f, 0.00f, 0.20f, 0.22f, 0.14f },
    /* 14 */ { "YM-2612 Chp",     NOVA_FM_ALGO_STACK,    1.00f, 3.00f, 0.95f, 0.99975f, 0.70f, 0.74f, 0.88f, 0.18f, 0.01f, 0.28f, 0.55f, 0.20f },
    /* 15 */ { "Cryo-Harp",       NOVA_FM_ALGO_PARALLEL, 3.00f, 6.01f, 0.15f, 0.99996f, 0.22f, 0.36f, 0.92f, 0.10f, 0.22f, 0.58f, 0.68f, 0.78f },
};

/* ============================================================================
 * TRACK 2: 16 Classic Wavetable / Hybrid / Keys / Ensemble Voices + SD WAV
 * ============================================================================ */
const nova_wt_preset_t g_nova_wt_presets[NOVA_NUM_VOICES] = {
    /* 00 */ { "Wave-St8 Pad",    0,  0.00f, 0.60f, 0.76f, 0.22f, 0.12f, 0.48f, 0.68f, 0.58f },
    /* 01 */ { "Proph-Reed",      1,  0.00f, 0.55f, 0.72f, 0.34f, 0.02f, 0.32f, 0.58f, 0.26f },
    /* 02 */ { "Wave-2.2 Ice",    2,  0.00f, 0.58f, 0.80f, 0.28f, 0.04f, 0.40f, 0.60f, 0.44f },
    /* 03 */ { "CMI-Vox Aah",     3,  0.00f, 0.62f, 0.74f, 0.20f, 0.16f, 0.52f, 0.75f, 0.60f },
    /* 04 */ { "Tape-400 Str",    4,  0.00f, 0.65f, 0.66f, 0.15f, 0.22f, 0.55f, 0.78f, 0.62f },
    /* 05 */ { "Tri-Ton Lush",    5,  0.00f, 0.64f, 0.78f, 0.18f, 0.18f, 0.56f, 0.76f, 0.68f },
    /* 06 */ { "Reed-200A EP",    6,  0.00f, 0.48f, 0.72f, 0.20f, 0.01f, 0.38f, 0.30f, 0.32f },
    /* 07 */ { "Drawbar-B3X",     7,  0.00f, 0.68f, 0.82f, 0.14f, 0.01f, 0.24f, 0.82f, 0.16f },
    /* 08 */ { "Thumb-Kalim",     8,  0.00f, 0.40f, 0.84f, 0.18f, 0.00f, 0.20f, 0.08f, 0.24f },
    /* 09 */ { "Nylon-Pluck",     9,  0.00f, 0.42f, 0.76f, 0.16f, 0.00f, 0.28f, 0.14f, 0.28f },
    /* 10 */ { "Chamber-Cel",     10, 0.00f, 0.66f, 0.64f, 0.18f, 0.20f, 0.50f, 0.80f, 0.54f },
    /* 11 */ { "Horn-Sect",       11, 0.00f, 0.58f, 0.78f, 0.24f, 0.06f, 0.36f, 0.66f, 0.30f },
    /* 12 */ { "Dub-Chord m7",    12, 0.00f, 0.52f, 0.62f, 0.42f, 0.01f, 0.26f, 0.24f, 0.36f },
    /* 13 */ { "Alpha-Hoover",    13, 0.00f, 0.70f, 0.84f, 0.36f, 0.03f, 0.34f, 0.72f, 0.28f },
    /* 14 */ { "Talk-Formant",    14, 0.00f, 0.60f, 0.78f, 0.44f, 0.08f, 0.44f, 0.70f, 0.48f },
    /* 15 */ { "SD Card WAV",     15, 0.00f, 0.55f, 0.85f, 0.15f, 0.02f, 0.45f, 0.65f, 0.45f },
};

/* ============================================================================
 * TRACK 3: 16 Classic Drum Machine Kits + SD Kit
 * ============================================================================ */
const nova_drum_kit_t g_nova_drum_kits[NOVA_NUM_VOICES] = {
    /* 00 */ { "V-Beats Kit",     50.0f, 175.0f, 0.99940f, 1.35f, 195.0f, 0.58f, 0.9988f, 0.9965f, 0.9991f, 125.0f, false },
    /* 01 */ { "Analog-880",      44.0f, 145.0f, 0.99962f, 1.25f, 180.0f, 0.52f, 0.9990f, 0.9960f, 0.9993f, 110.0f, false },
    /* 02 */ { "House-990",       54.0f, 210.0f, 0.99925f, 1.65f, 215.0f, 0.68f, 0.9986f, 0.9970f, 0.9992f, 138.0f, false },
    /* 03 */ { "KR-55 Box",       58.0f, 120.0f, 0.99910f, 1.10f, 240.0f, 0.45f, 0.9984f, 0.9958f, 0.9988f, 165.0f, false },
    /* 04 */ { "ER-1 Tribe",      48.0f, 240.0f, 0.99930f, 1.70f, 230.0f, 0.62f, 0.9985f, 0.9968f, 0.9990f, 150.0f, false },
    /* 05 */ { "V-Drum Metal",    62.0f, 260.0f, 0.99915f, 1.55f, 310.0f, 0.42f, 0.9987f, 0.9972f, 0.9991f, 190.0f, false },
    /* 06 */ { "LM-82 Pop",       52.0f, 160.0f, 0.99920f, 1.45f, 205.0f, 0.72f, 0.9991f, 0.9962f, 0.9990f, 130.0f, false },
    /* 07 */ { "DMX-Electro",     46.0f, 155.0f, 0.99935f, 1.60f, 190.0f, 0.66f, 0.9989f, 0.9964f, 0.9989f, 118.0f, false },
    /* 08 */ { "Acid-660",        56.0f, 135.0f, 0.99895f, 1.30f, 255.0f, 0.75f, 0.9982f, 0.9955f, 0.9989f, 155.0f, false },
    /* 09 */ { "Chi-770 Kit",     55.0f, 185.0f, 0.99915f, 1.40f, 225.0f, 0.64f, 0.9986f, 0.9966f, 0.9991f, 145.0f, false },
    /* 10 */ { "CR-78 Retro",     64.0f, 105.0f, 0.99885f, 1.05f, 270.0f, 0.48f, 0.9980f, 0.9952f, 0.9986f, 180.0f, false },
    /* 11 */ { "Hard-Gabber",     50.0f, 290.0f, 0.99958f, 3.20f, 220.0f, 0.74f, 0.9989f, 0.9974f, 0.9993f, 135.0f, false },
    /* 12 */ { "Lo-Fi Dusty",     45.0f, 125.0f, 0.99925f, 1.50f, 165.0f, 0.55f, 0.9984f, 0.9956f, 0.9987f, 102.0f, false },
    /* 13 */ { "8-Bit Chiptn",    68.0f, 320.0f, 0.99870f, 2.20f, 360.0f, 0.78f, 0.9978f, 0.9948f, 0.9982f, 220.0f, false },
    /* 14 */ { "Afro-Tribal",     52.0f, 165.0f, 0.99935f, 1.30f, 210.0f, 0.46f, 0.9988f, 0.9965f, 0.9990f, 172.0f, false },
    /* 15 */ { "SD Card Kit",     50.0f, 175.0f, 0.99940f, 1.35f, 195.0f, 0.58f, 0.9988f, 0.9965f, 0.9991f, 125.0f, true  },
};

static const char *k_acid_names[NOVA_NUM_VOICES] = {
    "TB-33 Squelch", "Acid-Sub 303", "Diode-Saw 33", "Reso-Scream",
    "Phacid-Slide",  "Detune-303",   "Hollow-Sq 33", "Tekno-Growl",
    "Liquid-303",    "Rubber-Bass",  "Overdrive-33", "Sub-Acid",
    "Bleep-303",     "Neuro-Sqush",  "Rave-Hoov33",  "Classic-303"
};
static const char *k_pluck_names[NOVA_NUM_VOICES] = {
    "KS-Acoustic",   "KS-Harp",      "KS-Koto",      "KS-Sitar",
    "KS-Clavinet",   "KS-MutedGtr",  "KS-Mandolin",  "KS-Banjo",
    "KS-CelloPlk",   "KS-Dulcimer",  "KS-SteelStr",  "KS-NylonGtr",
    "KS-Kalimba",    "KS-Harpsi",    "KS-GlassPlk",  "KS-SlapBass"
};
static const char *k_chord_names[NOVA_NUM_VOICES] = {
    "Dub-Min7 Pad",  "House-Min9",   "Lush-Maj7",    "Deep-Sus4",
    "Dream-Min11",   "Juno-Triad",   "Warm-5thPad",  "LoFi-Jazz7",
    "Space-Oct5",    "Analog-Str7",  "Vapor-Maj9",   "Cyber-Min6",
    "Rave-Stab m7",  "Glass-Add9",   "Organ-Chord",  "Ambient-Swl"
};
static const char *k_perc_names[NOVA_NUM_VOICES] = {
    "FM-Conga",      "FM-Bongo",     "FM-Woodblk",   "FM-Cowbell",
    "FM-LaserZap",   "FM-Metallic",  "FM-Tabla",     "FM-Agogo",
    "FM-Shaker",     "FM-RimPerc",   "FM-SonarPng",  "FM-SubTom",
    "FM-Glitch",     "FM-Clave",     "FM-GongHit",   "FM-KalimHit"
};

const char *nova_preset_get_name(uint8_t track, uint8_t voice_idx)
{
    uint8_t v = voice_idx & 15u;
    switch (track & 7u) {
    case 0:  return g_nova_va_presets[v].name;
    case 1:  return g_nova_fm_presets[v].name;
    case 2:  return g_nova_wt_presets[v].name;
    case 3:  return g_nova_drum_kits[v].name;
    case 4:  return k_acid_names[v];
    case 5:  return k_pluck_names[v];
    case 6:  return k_chord_names[v];
    default: return k_perc_names[v];
    }
}

void nova_preset_synth_wavetable(uint8_t wt_kind, float *dst, int len)
{
    if (!dst || len <= 0) return;
    float peak = 1e-6f;
    for (int i = 0; i < len; i++) {
        float ph = (2.0f * (float)M_PI * (float)i) / (float)len;
        float s = 0.0f;
        switch (wt_kind) {
        case 0: /* Korg Wavestate: shimmering glassy harmonic cluster */
            s = 0.55f * sinf(ph) + 0.35f * sinf(ph * 2.0f) + 0.25f * sinf(ph * 3.0f) +
                0.22f * sinf(ph * 6.0f) + 0.18f * sinf(ph * 9.0f) + 0.12f * sinf(ph * 12.0f);
            break;
        case 1: /* Korg Prophecy: physical reed/brass odd-dominant */
            for (int h = 1; h <= 15; h += 2) s += (1.0f / (float)h) * sinf(ph * (float)h);
            s += 0.25f * sinf(ph * 2.0f) + 0.15f * sinf(ph * 4.0f);
            break;
        case 2: /* PPG Wave 2.2: icy 8-bit digital wavetable */
            s = 0.5f * sinf(ph) + 0.4f * sinf(ph * 3.0f) + 0.35f * sinf(ph * 7.0f) +
                0.30f * sinf(ph * 11.0f) + 0.20f * sinf(ph * 15.0f);
            s = floorf(s * 16.0f) * (1.0f / 16.0f);
            break;
        case 3: /* Fairlight Vox: breathy choir formant peaks (h=1,3,5,8) */
            s = 0.65f * sinf(ph) + 0.30f * sinf(ph * 2.0f) + 0.42f * sinf(ph * 3.0f) +
                0.28f * sinf(ph * 5.0f) + 0.20f * sinf(ph * 8.0f);
            break;
        case 4: /* Mellotron Strings: warm tape saw with soft HF rolloff */
            for (int h = 1; h <= 10; h++) s += (1.0f / powf((float)h, 1.25f)) * sinf(ph * (float)h);
            break;
        case 5: /* Korg Triton Pad: lush octave + fifth harmonic chord */
            s = 0.55f * sinf(ph) + 0.45f * sinf(ph * 2.0f) + 0.38f * sinf(ph * 3.0f) +
                0.30f * sinf(ph * 4.0f) + 0.20f * sinf(ph * 6.0f);
            break;
        case 6: /* Wurlitzer EP: warm fundamental + barky 3rd/5th reed */
            s = 0.78f * sinf(ph) + 0.20f * sinf(ph * 2.0f) + 0.34f * sinf(ph * 3.0f) +
                0.14f * sinf(ph * 5.0f) + 0.08f * sinf(ph * 7.0f);
            break;
        case 7: /* Hammond B3: classic 888000000 + percussion drawbars */
            s = 0.55f * sinf(ph) + 0.50f * sinf(ph * 2.0f) + 0.45f * sinf(ph * 3.0f) +
                0.35f * sinf(ph * 4.0f) + 0.22f * sinf(ph * 6.0f) + 0.18f * sinf(ph * 8.0f);
            break;
        case 8: /* Kalimba Pluck: woody pure fundamental + subtle metallic overtone */
            s = 0.85f * sinf(ph) + 0.18f * sinf(ph * 4.0f) + 0.12f * sinf(ph * 7.0f);
            break;
        case 9: /* Nylon Guitar: warm plucked string spectrum */
            for (int h = 1; h <= 8; h++) s += (1.0f / (float)(h * h)) * sinf(ph * (float)h) * (h == 4 ? 0.2f : 1.0f);
            break;
        case 10: /* Cello Ensemble: bowed warm resonant low-mid */
            for (int h = 1; h <= 12; h++) s += (1.0f / (float)h) * expf(-0.08f * (float)h) * sinf(ph * (float)h);
            break;
        case 11: /* Brass Section: bold bright brass harmonics */
            for (int h = 1; h <= 14; h++) {
                float w = expf(-0.04f * (float)((h - 4) * (h - 4)));
                s += (0.5f / (float)h + 0.4f * w) * sinf(ph * (float)h);
            }
            break;
        case 12: /* Dub Chord m7: root + minor3rd (~1.189) + 5th (1.5) + min7 (~1.78) approximated in harmonic overtone stack */
            s = 0.48f * sinf(ph * 2.0f) + 0.42f * sinf(ph * 3.0f) + 0.36f * sinf(ph * 5.0f) +
                0.32f * sinf(ph * 7.0f) + 0.25f * sinf(ph * 10.0f) + 0.20f * sinf(ph * 12.0f);
            break;
        case 13: /* Rave Hoover: aggressive saw + octave PWM buzz */
            for (int h = 1; h <= 18; h++) s += ((h & 1) ? 1.0f : 0.65f) / (float)h * sinf(ph * (float)h);
            break;
        default: /* 14: Vocal Formant (twin vowel resonance peaks at h=4 & h=10) */
            for (int h = 1; h <= 16; h++) {
                float f1 = expf(-0.22f * (float)((h - 4) * (h - 4)));
                float f2 = expf(-0.18f * (float)((h - 10) * (h - 10)));
                s += (0.25f / (float)h + 0.7f * f1 + 0.55f * f2) * sinf(ph * (float)h);
            }
            break;
        }
        dst[i] = s;
        if (fabsf(s) > peak) peak = fabsf(s);
    }
    float inv = 0.90f / peak;
    for (int i = 0; i < len; i++) dst[i] *= inv;
}
