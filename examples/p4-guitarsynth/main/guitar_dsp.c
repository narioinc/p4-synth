#include "guitar_dsp.h"
#include "strata_drums.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_pitch.h"
#include "p4synth/p4_fastmath.h"
#include "p4synth/p4_patch_io.h"

#include <stdio.h>
#include <string.h>
#include <math.h>
#include "esp_attr.h"
#include "esp_heap_caps.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

#define GRAIN_BUF_LEN 16384U /* ~341 ms @ 48 kHz (int16 stereo = 64 KB internal SRAM — zero PSRAM stalls!) */
#define GRAIN_BUF_MSK (GRAIN_BUF_LEN - 1U)
#define COMB_BUF_LEN  4096U
#define COMB_BUF_MSK  (COMB_BUF_LEN - 1U)

/* ── 56 Curated Studio Guitar-Synth Engines (Trademark-Free Names) ──────── */
static const gsynth_engine_meta_t k_engines[GSYNTH_NUM_ENGINES] = {
    /* BANK 1: ANALOG & MONO/POLY SYNTHS (0..7) */
    { "LADDER SUB",      "Analog -1/-2 Oct + 24dB Ladder", GSYNTH_BANK_ANALOG,
      { "SUB -1", "SUB -2", "CUTOFF", "RESO" }, { 0.85f, 0.30f, 0.42f, 0.55f },
      0.78f, 0.30f, 0.25f, 0.12f, 0.45f, 0.55f, 0.18f },
    { "POLY SAW V",      "Poly Saw/Fold + Ensemble",       GSYNTH_BANK_ANALOG,
      { "FOLD",   "OCTAVE", "CUTOFF", "CHORUS" }, { 0.55f, 0.35f, 0.62f, 0.60f },
      0.75f, 0.38f, 0.35f, 0.20f, 0.62f, 0.45f, 0.32f },
    { "PWM ENSEMBLE",    "Dynamic PWM + 4-Tap BBD Chorus", GSYNTH_BANK_ANALOG,
      { "PWM",    "SWELL",  "CUTOFF", "CHORUS" }, { 0.60f, 0.35f, 0.58f, 0.78f },
      0.82f, 0.42f, 0.38f, 0.22f, 0.72f, 0.40f, 0.42f },
    { "BRASS SWELL",     "Bowed Brass Swell + Ladder",     GSYNTH_BANK_ANALOG,
      { "ATTACK", "ENV MOD","CUTOFF", "RESO" }, { 0.45f, 0.72f, 0.36f, 0.42f },
      0.85f, 0.36f, 0.30f, 0.18f, 0.70f, 0.42f, 0.38f },
    { "ACID SQUELCH",    "Resonant Acid Filter Synth",     GSYNTH_BANK_ANALOG,
      { "ACCENT", "DRIVE",  "CUTOFF", "RESO" }, { 0.78f, 0.55f, 0.30f, 0.82f },
      0.80f, 0.26f, 0.42f, 0.24f, 0.42f, 0.50f, 0.16f },
    { "WEST FOLD LPG",   "West-Coast Wavefolder + LPG",    GSYNTH_BANK_ANALOG,
      { "FOLD",   "SYMM",   "LPG DEC","RESO" }, { 0.72f, 0.30f, 0.52f, 0.40f },
      0.78f, 0.34f, 0.38f, 0.22f, 0.60f, 0.38f, 0.30f },
    { "DUAL-FILT LEAD",  "Dual HP+LP Resonant Synth Lead", GSYNTH_BANK_ANALOG,
      { "HPF PK", "LPF CUT","ENV AMT","DRIVE" }, { 0.32f, 0.58f, 0.65f, 0.48f },
      0.80f, 0.32f, 0.35f, 0.20f, 0.50f, 0.48f, 0.22f },
    { "DRAWBAR ORGAN",   "Sub + Fund + +1 Oct Rotary",     GSYNTH_BANK_ANALOG,
      { "SUB",    "UPPER",  "ROTARY", "TONE" }, { 0.58f, 0.68f, 0.45f, 0.65f },
      0.82f, 0.28f, 0.20f, 0.10f, 0.58f, 0.50f, 0.32f },

    /* BANK 2: ENVELOPE, FILTER & FORMANT SYNTHS (8..15) */
    { "FUNK ENV WAH",    "Funk Envelope Resonant Filter",  GSYNTH_BANK_FILTER,
      { "SENS",   "BASE",   "Q RESO", "LP/BP" }, { 0.72f, 0.22f, 0.75f, 0.55f },
      0.88f, 0.28f, 0.25f, 0.10f, 0.40f, 0.55f, 0.16f },
    { "TALKBOX VOWEL",   "Dual Formant Vowel Filter",      GSYNTH_BANK_FILTER,
      { "VOWEL",  "ENV SWP","Q BITE", "DRIVE" }, { 0.35f, 0.68f, 0.76f, 0.40f },
      0.85f, 0.32f, 0.30f, 0.16f, 0.52f, 0.45f, 0.24f },
    { "STEP FILTER 8",   "8-Step Tempo Filter Sequencer",  GSYNTH_BANK_FILTER,
      { "RATE",   "DEPTH",  "RESO",   "PATT" }, { 0.48f, 0.78f, 0.72f, 0.25f },
      0.85f, 0.36f, 0.40f, 0.24f, 0.55f, 0.45f, 0.25f },
    { "LFO WOBBLE",      "Sub Synth + Synced LFO Ladder",  GSYNTH_BANK_FILTER,
      { "RATE",   "DEPTH",  "SUB",    "RESO" }, { 0.42f, 0.76f, 0.65f, 0.68f },
      0.82f, 0.30f, 0.32f, 0.18f, 0.48f, 0.50f, 0.20f },
    { "SAMPLE & HOLD",   "Stepped Random Sci-Fi Filter",   GSYNTH_BANK_FILTER,
      { "RATE",   "RANGE",  "RESO",   "SLEW" }, { 0.52f, 0.80f, 0.78f, 0.15f },
      0.85f, 0.40f, 0.45f, 0.28f, 0.62f, 0.40f, 0.30f },
    { "CHOIR FORMANT",   "Bowed 3-Band Vocal Synth Pad",   GSYNTH_BANK_FILTER,
      { "VOWEL",  "SWELL",  "CHORUS", "AIR" }, { 0.45f, 0.58f, 0.75f, 0.62f },
      0.88f, 0.46f, 0.42f, 0.24f, 0.82f, 0.35f, 0.54f },
    { "COMB SITAR",      "Tuned Karplus-Strong Resonator", GSYNTH_BANK_FILTER,
      { "PITCH",  "DECAY",  "DAMP",   "BRIGHT" }, { 0.42f, 0.78f, 0.35f, 0.68f },
      0.72f, 0.36f, 0.35f, 0.20f, 0.65f, 0.40f, 0.34f },
    { "PHASER SYNTH",    "6-Stage All-Pass + Notch Sweep", GSYNTH_BANK_FILTER,
      { "RATE",   "DEPTH",  "FDBK",   "NOTCH" }, { 0.32f, 0.82f, 0.68f, 0.50f },
      0.82f, 0.38f, 0.35f, 0.20f, 0.60f, 0.45f, 0.30f },

    /* BANK 3: PITCH, SHIMMER & GRANULAR CLOUDS (16..23) */
    { "ANGEL SHIMMER",   "+1 Oct Shimmer + FDN Cathedral", GSYNTH_BANK_PITCH,
      { "SHIMMER","FEEDBK", "TONE",   "CHORUS" }, { 0.68f, 0.48f, 0.65f, 0.50f },
      0.78f, 0.46f, 0.42f, 0.26f, 0.88f, 0.32f, 0.62f },
    { "CRYSTAL FIFTHS",  "+5th & +1 Oct Synth Harmony",    GSYNTH_BANK_PITCH,
      { "+5TH",   "+OCT",   "CUTOFF", "CHORUS" }, { 0.62f, 0.48f, 0.70f, 0.55f },
      0.75f, 0.44f, 0.42f, 0.28f, 0.76f, 0.38f, 0.45f },
    { "BARITONE -12",    "Polyphonic -1 Oct Synth Bass",   GSYNTH_BANK_PITCH,
      { "OCT MIX","CUTOFF", "RESO",   "DRIVE" }, { 0.82f, 0.54f, 0.35f, 0.32f },
      0.80f, 0.28f, 0.22f, 0.10f, 0.45f, 0.55f, 0.18f },
    { "MICROPITCH 12S",  "Stereo Dual Micro-Detune",       GSYNTH_BANK_PITCH,
      { "DETUNE", "WIDTH",  "AIR",    "CHORUS" }, { 0.45f, 0.85f, 0.72f, 0.40f },
      0.68f, 0.40f, 0.36f, 0.22f, 0.66f, 0.40f, 0.35f },
    { "VIOLIN SWELL",    "Auto-Bowed Ambient Pad",         GSYNTH_BANK_PITCH,
      { "SWELL",  "SHIMMER","TONE",   "CHORUS" }, { 0.55f, 0.42f, 0.60f, 0.62f },
      0.92f, 0.50f, 0.48f, 0.32f, 0.86f, 0.34f, 0.58f },
    { "REVERSE CLOUD",   "Windowed Reverse Granular Tail", GSYNTH_BANK_PITCH,
      { "GRAIN",  "TONE",   "SHIMMER","FDBK" }, { 0.48f, 0.65f, 0.35f, 0.42f },
      0.76f, 0.42f, 0.40f, 0.24f, 0.80f, 0.36f, 0.52f },
    { "FREEZE DRONE",    "Infinite Chord Pad + Solo Dry",  GSYNTH_BANK_PITCH,
      { "CLOUD",  "CUTOFF", "MOD",    "SWELL" }, { 0.65f, 0.58f, 0.50f, 0.55f },
      0.72f, 0.45f, 0.40f, 0.22f, 0.85f, 0.35f, 0.55f },
    { "ARP PITCH STEP",  "Tempo Pitch-Shift Arpeggiator",  GSYNTH_BANK_PITCH,
      { "RATE",   "SCALE",  "CUTOFF", "MIX" }, { 0.46f, 0.30f, 0.72f, 0.78f },
      0.80f, 0.36f, 0.42f, 0.26f, 0.66f, 0.42f, 0.34f },

    /* BANK 4: MODULATION, RING, LO-FI & SCI-FI (24..31) */
    { "RINGMOD BELLS",   "Stereo Audio-Rate Ring Mod",     GSYNTH_BANK_MODFX,
      { "FREQ",   "ENV FRQ","LFO",    "TONE" }, { 0.38f, 0.35f, 0.25f, 0.64f },
      0.72f, 0.38f, 0.40f, 0.24f, 0.68f, 0.42f, 0.38f },
    { "FREQ SHIFTER",    "Barberpole Quadrature Shifter",  GSYNTH_BANK_MODFX,
      { "SHIFT",  "RANGE",  "FDBK",   "WIDTH" }, { 0.56f, 0.35f, 0.32f, 0.85f },
      0.74f, 0.40f, 0.38f, 0.22f, 0.64f, 0.44f, 0.34f },
    { "JET FLANGER TZ",  "Through-Zero Tape Jet Flanger",  GSYNTH_BANK_MODFX,
      { "RATE",   "DEPTH",  "FDBK",   "TONE" }, { 0.28f, 0.75f, 0.68f, 0.70f },
      0.80f, 0.36f, 0.32f, 0.18f, 0.58f, 0.45f, 0.28f },
    { "ROTARY CAB",      "Dual-Rotor Horn + Drum Cabinet", GSYNTH_BANK_MODFX,
      { "SPEED",  "HORN",   "DRIVE",  "DEPTH" }, { 0.48f, 0.68f, 0.28f, 0.75f },
      0.85f, 0.28f, 0.20f, 0.10f, 0.54f, 0.48f, 0.28f },
    { "VINYL LO-FI",     "Warm Bitcrush + Tape Radio",     GSYNTH_BANK_MODFX,
      { "BITS",   "CRUSH",  "WARP",   "BAND" }, { 0.45f, 0.38f, 0.55f, 0.52f },
      0.78f, 0.40f, 0.36f, 0.22f, 0.62f, 0.58f, 0.34f },
    { "PULSE 8-BIT",     "Square Pulse + 4-Bit Chiptune",  GSYNTH_BANK_MODFX,
      { "CRUSH",  "SUB",    "GATE",   "TONE" }, { 0.62f, 0.55f, 0.40f, 0.68f },
      0.86f, 0.26f, 0.30f, 0.16f, 0.38f, 0.55f, 0.14f },
    { "STEREO CHOPPER",  "Harmonic Pan-Tremolo + Filter",  GSYNTH_BANK_MODFX,
      { "RATE",   "DEPTH",  "SHAPE",  "WIDTH" }, { 0.48f, 0.80f, 0.40f, 0.85f },
      0.88f, 0.38f, 0.36f, 0.20f, 0.60f, 0.44f, 0.30f },
    { "STUDIO CLEAN",    "Opto Comp + Dimension + Space",  GSYNTH_BANK_MODFX,
      { "COMP",   "CHORUS", "TREBLE", "BASS" }, { 0.42f, 0.38f, 0.56f, 0.52f },
      0.60f, 0.40f, 0.34f, 0.22f, 0.64f, 0.42f, 0.34f },

    /* BANK 5: CLASSIC CHIPTUNE SILICON (32..39 - Cryptic Names) */
    { "PULSE 2A-03",     "12/25/50% Duty Pulse + Tri Sub", GSYNTH_BANK_CHIPTUNE,
      { "DUTY",   "TRI SUB","CRUSH",  "TONE" }, { 0.35f, 0.62f, 0.35f, 0.72f },
      0.86f, 0.24f, 0.28f, 0.14f, 0.35f, 0.55f, 0.14f },
    { "POCKET DMG-01",   "Stepped 4-Bit Wave + Duty Swp",  GSYNTH_BANK_CHIPTUNE,
      { "DUTY SW","4B WAVE","STEP",   "TONE" }, { 0.55f, 0.58f, 0.48f, 0.68f },
      0.88f, 0.22f, 0.30f, 0.16f, 0.32f, 0.58f, 0.12f },
    { "SILICON 6581",    "PWM + Saw Hybrid + Grit Filter", GSYNTH_BANK_CHIPTUNE,
      { "PWM",    "CUTOFF", "GRIT Q", "SUB" }, { 0.62f, 0.48f, 0.72f, 0.55f },
      0.88f, 0.32f, 0.36f, 0.20f, 0.48f, 0.48f, 0.22f },
    { "FM CHIP 2612",    "16-Bit Metallic FM + 9-Bit DAC", GSYNTH_BANK_CHIPTUNE,
      { "FM IDX", "RATIO",  "9B DAC", "TONE" }, { 0.65f, 0.42f, 0.50f, 0.70f },
      0.84f, 0.28f, 0.32f, 0.18f, 0.44f, 0.50f, 0.20f },
    { "POLY LFSR-8",     "Poly-LFSR Buzz Square + Sub",    GSYNTH_BANK_CHIPTUNE,
      { "POLY NZ","SUB -1", "SUB -2", "TONE" }, { 0.48f, 0.68f, 0.35f, 0.65f },
      0.88f, 0.24f, 0.28f, 0.14f, 0.36f, 0.55f, 0.14f },
    { "BRR ECHO 700",    "16-Bit Warm BRR + Stereo Echo",  GSYNTH_BANK_CHIPTUNE,
      { "BRR BIT","WARMTH", "CHORUS", "SWELL" }, { 0.45f, 0.60f, 0.58f, 0.28f },
      0.82f, 0.36f, 0.48f, 0.34f, 0.66f, 0.45f, 0.34f },
    { "ARCADE 60HZ",     "Fast 60Hz Chip Chord Arpeggio",  GSYNTH_BANK_CHIPTUNE,
      { "ARP SPD","CHORD",  "DUTY",   "TONE" }, { 0.58f, 0.25f, 0.40f, 0.74f },
      0.88f, 0.28f, 0.36f, 0.20f, 0.42f, 0.50f, 0.18f },
    { "LASER LFSR-NZ",   "Square Lead + Pick LFSR Noise",  GSYNTH_BANK_CHIPTUNE,
      { "NOISE",  "DECAY",  "TRI SUB","TONE" }, { 0.60f, 0.42f, 0.58f, 0.70f },
      0.88f, 0.26f, 0.34f, 0.18f, 0.40f, 0.52f, 0.16f },

    /* BANK 6: LUSH / AMBIENT SYNTHS (40..47) */
    { "EVENT HORIZON",   "Deep Swell + Warm Sub + Space",  GSYNTH_BANK_AMBIENT,
      { "SWELL",  "WARMTH", "SUB PAD","CHORUS" }, { 0.62f, 0.48f, 0.45f, 0.72f },
      0.86f, 0.54f, 0.52f, 0.36f, 0.92f, 0.30f, 0.68f },
    { "ETHEREAL BLOOM",  "Bowed +5th/+Oct Mist Cathedral", GSYNTH_BANK_AMBIENT,
      { "BLOOM",  "SHIMMER","CHORUS", "AIR" }, { 0.58f, 0.62f, 0.70f, 0.68f },
      0.88f, 0.52f, 0.50f, 0.34f, 0.90f, 0.28f, 0.66f },
    { "SOLAR WIND",      "Breathing Dual-Filter Drone",    GSYNTH_BANK_AMBIENT,
      { "DRIFT",  "DEPTH",  "WARMTH", "SUB" }, { 0.24f, 0.68f, 0.55f, 0.42f },
      0.84f, 0.58f, 0.55f, 0.38f, 0.88f, 0.34f, 0.62f },
    { "GLASS MARIMBA",   "Crystalline Chime + Shimmer",    GSYNTH_BANK_AMBIENT,
      { "SPARKLE","CHIME",  "TONE",   "CHORUS" }, { 0.64f, 0.55f, 0.76f, 0.52f },
      0.78f, 0.44f, 0.46f, 0.32f, 0.84f, 0.26f, 0.56f },
    { "TAPE MEMORY",     "Nostalgic Warm Wow/Flutter Pad", GSYNTH_BANK_AMBIENT,
      { "WOW",    "WARMTH", "SWELL",  "CHORUS" }, { 0.55f, 0.46f, 0.48f, 0.76f },
      0.84f, 0.48f, 0.52f, 0.38f, 0.84f, 0.44f, 0.58f },
    { "DEEP OCEAN SUB",  "Velvet -1 Oct Whale Sub-Pad",    GSYNTH_BANK_AMBIENT,
      { "SUB",    "CUTOFF", "SWELL",  "DRIFT" }, { 0.78f, 0.34f, 0.58f, 0.62f },
      0.86f, 0.56f, 0.48f, 0.30f, 0.90f, 0.48f, 0.64f },
    { "CELESTIAL CHOIR", "Lush Vowel Pad + Angel +1 Oct",  GSYNTH_BANK_AMBIENT,
      { "VOWEL",  "SWELL",  "ANGEL",  "CHORUS" }, { 0.42f, 0.60f, 0.55f, 0.74f },
      0.88f, 0.50f, 0.46f, 0.30f, 0.90f, 0.30f, 0.66f },
    { "CLOUD FREEZE",    "Velvet Grain Pad (Tap FREEZE)",  GSYNTH_BANK_AMBIENT,
      { "CLOUD",  "CUTOFF", "SHIMMER","BREATH" }, { 0.72f, 0.54f, 0.45f, 0.58f },
      0.82f, 0.52f, 0.48f, 0.30f, 0.92f, 0.32f, 0.64f },

    /* BANK 7: INDUSTRIAL / DARK SYNTHS (48..55) */
    { "IRON SAW GRIND",  "Asymmetric Fold + Sub + Ladder", GSYNTH_BANK_INDUST,
      { "GRIND",  "SUB",    "CUTOFF", "RESO" }, { 0.72f, 0.62f, 0.54f, 0.68f },
      0.86f, 0.24f, 0.28f, 0.14f, 0.42f, 0.55f, 0.18f },
    { "CYBERPUNK BASS",  "Dark FM Reese + -1 Oct Ladder",  GSYNTH_BANK_INDUST,
      { "FM GRIT","SUB",    "WOBBLE", "CUTOFF" }, { 0.68f, 0.70f, 0.36f, 0.48f },
      0.88f, 0.26f, 0.30f, 0.14f, 0.44f, 0.56f, 0.18f },
    { "METAL RING",      "Harsh RingMod + Decimator Bite", GSYNTH_BANK_INDUST,
      { "RING HZ","CRUSH",  "BITE Q", "DRIVE" }, { 0.52f, 0.48f, 0.65f, 0.60f },
      0.84f, 0.28f, 0.34f, 0.18f, 0.48f, 0.52f, 0.22f },
    { "STATIC GATE",     "Gated Metallic Static + Sub",    GSYNTH_BANK_INDUST,
      { "STATIC", "SUB",    "CUTOFF", "DRIVE" }, { 0.58f, 0.66f, 0.58f, 0.62f },
      0.86f, 0.22f, 0.26f, 0.12f, 0.38f, 0.58f, 0.16f },
    { "DISTORTED ACID",  "Overdriven Fold + Acid Ladder",  GSYNTH_BANK_INDUST,
      { "FOLD",   "ACCENT", "CUTOFF", "RESO" }, { 0.74f, 0.72f, 0.34f, 0.84f },
      0.86f, 0.26f, 0.38f, 0.20f, 0.44f, 0.52f, 0.18f },
    { "MACHINE STUTTER", "Industrial Chopper + Bit Sub",   GSYNTH_BANK_INDUST,
      { "RATE",   "CRUSH",  "SUB",    "DEPTH" }, { 0.56f, 0.52f, 0.60f, 0.86f },
      0.88f, 0.30f, 0.38f, 0.22f, 0.46f, 0.54f, 0.20f },
    { "SUB-ZERO DRONE",  "Dark -12/-2 Oct + Jet Flanger",  GSYNTH_BANK_INDUST,
      { "SUB -2", "FLANGE", "CUTOFF", "GRIT" }, { 0.72f, 0.68f, 0.36f, 0.55f },
      0.88f, 0.38f, 0.44f, 0.24f, 0.78f, 0.58f, 0.46f },
    { "GLITCH BITFOLD",  "S&H Bitcrush + Fold + Notch",    GSYNTH_BANK_INDUST,
      { "RATE",   "FOLD",   "CRUSH",  "NOTCH" }, { 0.54f, 0.66f, 0.58f, 0.62f },
      0.86f, 0.32f, 0.40f, 0.24f, 0.50f, 0.50f, 0.22f },
};

/* ── DSP Engine State ────────────────────────────────────────────────────── */
static float s_sr = 48000.0f;
static volatile uint8_t s_engine = 0;
static gsynth_params_t s_params;
static gsynth_params_t s_sm; /* Smoothed Core 1 parameters */
static float s_switch_fade = 1.0f;

/* Shared Layer 1 Studio FX blocks */
static p4_moog_ladder_t  s_moog_l, s_moog_r;
static p4_cytomic_svf_t  s_svf_a, s_svf_b, s_svf_c;
static p4_chorus_t       s_chorus;
static p4_tape_delay_t   s_delay;
static p4_fdn_reverb_t   s_reverb;
static p4_compressor_t   s_limiter;
static p4_wavefolder_t   s_folder;
static p4_bitcrusher_t   s_crusher;
static p4_phaser_t       s_phaser;
static p4_flanger_t      s_flanger;
static p4_pitch_shifter_t s_pitch_a;
static p4_pitch_shifter_t s_pitch_b;

/* Internal SRAM Grain / Reverse / Freeze (int16_t = zero PSRAM bus contention!) & Comb buffers */
static int16_t *s_grain_l = NULL;
static int16_t *s_grain_r = NULL;
static uint32_t s_grain_wr = 0;
static float s_rev_phase = 0.0f;
static float s_frz_phase = 0.0f;
static uint32_t s_frz_start = 0;
static bool s_frz_latched = false;
static float s_frz_env = 0.0f;

static float *s_comb_buf = NULL;
static uint32_t s_comb_wr = 0;
static float s_comb_lp = 0.0f;

/* Preamp, Envelope, Divider, LFO & Telemetry state */
static float s_hpf_x1 = 0.0f, s_hpf_y1 = 0.0f;
static float s_hpf2_x1 = 0.0f, s_hpf2_y1 = 0.0f;
static float s_bass_lp = 0.0f;
static float s_env_fast = 0.0f, s_env_smooth = 0.0f, s_env_slow = 0.0f;
static float s_swell_env = 0.0f;
static float s_gate_gain = 0.0f;
static float s_comp_gain = 1.0f;
static float s_wet_env = 0.15f;
static float s_wet_agc = 1.5f;
static float s_sub_lp = 0.0f;
static bool  s_sub_hi = false;
static float s_sub1_ff = 1.0f, s_sub2_ff = 1.0f;
static float s_sub1_sm = 0.0f, s_sub2_sm = 0.0f;
static float s_lfo_ph = 0.0f;
static float s_car_ph = 0.0f;
static float s_sh_val = 0.5f, s_sh_sm = 0.5f;
static uint32_t s_rng = 0x12345678u;
static uint8_t  s_step_idx = 0;
static float    s_hilb_z[4] = {0};
static uint16_t s_lfsr = 0xACE1u;
static float    s_chip_atk_env = 0.0f;
static float    s_prev_env_fast = 0.0f;
static float    s_tri_acc = 0.0f;
static float    s_stutter_sm = 1.0f;

static float s_dry_pk = 0.0f, s_wet_pk = 0.0f;

static inline float IRAM_ATTR clampf(float v, float lo, float hi)
{
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline float IRAM_ATTR fast_tanh(float x)
{
    if (x < -3.0f) return -1.0f;
    if (x >  3.0f) return  1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

/* Transparent C1 soft-knee mastering ceiling: linear below 0.78, smoothly rounds off to 0.96 */
static inline float IRAM_ATTR soft_ceiling(float x)
{
    float ax = fabsf(x);
    if (ax <= 0.78f) return x;
    float excess = ax - 0.78f;
    float rounded = 0.78f + 0.18f * fast_tanh(excess * (1.0f / 0.18f));
    return (x < 0.0f) ? -rounded : rounded;
}

static inline float IRAM_ATTR next_rand01(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)((s_rng >> 8) & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

/* Fast IRAM power base^exp via p4_fast_exp2f(log2(base) * exp) — avoids Flash-XIP libm powf() */
static inline float IRAM_ATTR fast_pow2_base(float log2_base, float exp)
{
    return p4_fast_exp2f(log2_base * exp);
}

bool gsynth_init(float sample_rate)
{
    s_sr = sample_rate > 1000.0f ? sample_rate : 48000.0f;

    p4_moog_init(&s_moog_l, s_sr);
    p4_moog_init(&s_moog_r, s_sr);
    p4_svf_init(&s_svf_a, s_sr);
    p4_svf_init(&s_svf_b, s_sr);
    p4_svf_init(&s_svf_c, s_sr);
    p4_chorus_init(&s_chorus, s_sr);
    p4_tape_delay_init(&s_delay, s_sr, 1400);
    p4_fdn_reverb_init(&s_reverb, s_sr);
    p4_comp_init(&s_limiter, s_sr);
    p4_comp_set(&s_limiter, 0.72f, 8.0f, 0.8f, 65.0f, 1.35f);
    p4_wavefolder_init(&s_folder);
    p4_bitcrusher_init(&s_crusher);
    p4_phaser_init(&s_phaser, s_sr);
    p4_flanger_init(&s_flanger, s_sr);
    p4_pitch_init(&s_pitch_a, s_sr);
    p4_pitch_init(&s_pitch_b, s_sr);

    s_grain_l = (int16_t *)heap_caps_calloc(GRAIN_BUF_LEN, sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    s_grain_r = (int16_t *)heap_caps_calloc(GRAIN_BUF_LEN, sizeof(int16_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_grain_l) s_grain_l = (int16_t *)heap_caps_calloc(GRAIN_BUF_LEN, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_grain_r) s_grain_r = (int16_t *)heap_caps_calloc(GRAIN_BUF_LEN, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    s_comb_buf = (float *)heap_caps_calloc(COMB_BUF_LEN, sizeof(float), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!s_comb_buf) {
        s_comb_buf = (float *)heap_caps_calloc(COMB_BUF_LEN, sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }

    memset(&s_params, 0, sizeof(s_params));
    s_params.in_gain = 0.62f; /* ~2.7x clean guitar preamp headroom for USB Hi-Z dry out */
    s_params.gate    = 0.22f; /* gentle pickup noise gate */
    gsynth_select_engine(0);
    s_sm = s_params;
    return true;
}

void gsynth_select_engine(uint8_t engine_idx)
{
    if (engine_idx >= GSYNTH_NUM_ENGINES) engine_idx = 0;
    const gsynth_engine_meta_t *m = &k_engines[engine_idx];
    s_engine = engine_idx;
    for (int i = 0; i < 4; i++) s_params.p[i] = m->p_def[i];
    s_params.mix      = m->def_mix;
    s_params.dly_time = m->def_dly_time;
    s_params.dly_fb   = m->def_dly_fb;
    s_params.dly_mix  = m->def_dly_mix;
    s_params.rev_size = m->def_rev_size;
    s_params.rev_damp = m->def_rev_damp;
    s_params.rev_mix  = m->def_rev_mix;
    s_switch_fade = 0.0f;
    if (strata_drums_state()->sync_kit) {
        strata_drums_select_kit((uint8_t)m->bank, false);
    }
}

uint8_t gsynth_get_engine(void) { return s_engine; }

const gsynth_engine_meta_t *gsynth_get_meta(uint8_t engine_idx)
{
    return &k_engines[engine_idx < GSYNTH_NUM_ENGINES ? engine_idx : 0];
}

gsynth_params_t *gsynth_params(void) { return &s_params; }

void IRAM_ATTR gsynth_process_block(const float *in_l, const float *in_r,
                                    float *out_l, float *out_r, size_t nframes)
{
    if (!in_l || !in_r || !out_l || !out_r || nframes == 0) return;

    /* Smooth parameters once per 64-frame block (~1.33 ms) */
    const float sc = 0.18f;
    for (int i = 0; i < 4; i++) s_sm.p[i] += sc * (s_params.p[i] - s_sm.p[i]);
    s_sm.in_gain  += sc * (s_params.in_gain  - s_sm.in_gain);
    s_sm.gate     += sc * (s_params.gate     - s_sm.gate);
    s_sm.mix      += sc * (s_params.mix      - s_sm.mix);
    s_sm.dly_time += sc * (s_params.dly_time - s_sm.dly_time);
    s_sm.dly_fb   += sc * (s_params.dly_fb   - s_sm.dly_fb);
    s_sm.dly_mix  += sc * (s_params.dly_mix  - s_sm.dly_mix);
    s_sm.rev_size += sc * (s_params.rev_size - s_sm.rev_size);
    s_sm.rev_damp += sc * (s_params.rev_damp - s_sm.rev_damp);
    s_sm.rev_mix  += sc * (s_params.rev_mix  - s_sm.rev_mix);

    const uint8_t eng = s_engine;
    const float p0 = s_sm.p[0], p1 = s_sm.p[1], p2 = s_sm.p[2], p3 = s_sm.p[3];
    const float in_gain = 0.5f + s_sm.in_gain * 3.5f;
    const float gate_thr = s_sm.gate * s_sm.gate * 0.035f;
    const bool  bypass = s_params.bypass;
    const bool  freeze = s_params.freeze;

    static float dry_buf[128];
    static float wet_l[128];
    static float wet_r[128];
    static float aux_l[128];
    static float aux_r[128];

    /* Latch freeze window start on rising edge */
    if (freeze && !s_frz_latched) {
        s_frz_latched = true;
        s_frz_start = (s_grain_wr - 12000U) & GRAIN_BUF_MSK;
    } else if (!freeze) {
        s_frz_latched = false;
    }

    /* Pre-configure block-rate FX helpers */
    float lfo_rate = 0.25f + p0 * 9.5f;
    if (eng == 10 || eng == 12 || eng == 23) lfo_rate = 1.0f + p0 * 11.0f;
    if (eng == 38) lfo_rate = 6.0f + p0 * 26.0f; /* Fast 6..32 Hz classic chiptune chord arpeggio! */
    if (eng == 42 || eng == 47) lfo_rate = 0.08f + p0 * 1.4f; /* Ultra-slow ambient breathing */
    if (eng == 53) lfo_rate = 3.5f + p0 * 18.0f; /* Brutal industrial stutter chopper */

    /* Vowel formant table (F1, F2 Hz) for A, E, I, O, U */
    static const float k_vf1[5] = { 730.0f, 530.0f, 270.0f, 570.0f, 300.0f };
    static const float k_vf2[5] = { 1090.0f, 1840.0f, 2290.0f, 840.0f, 870.0f };
    /* 8-step filter pattern */
    static const float k_step_pat[4][8] = {
        { 0.15f, 0.85f, 0.35f, 0.95f, 0.20f, 0.70f, 0.45f, 1.00f },
        { 0.10f, 0.25f, 0.45f, 0.65f, 0.85f, 1.00f, 0.65f, 0.35f },
        { 1.00f, 0.15f, 0.80f, 0.15f, 0.90f, 0.20f, 0.75f, 0.40f },
        { 0.20f, 0.95f, 0.20f, 0.50f, 0.95f, 0.20f, 0.80f, 0.30f },
    };
    /* Arpeggio pitch intervals (semitones) */
    static const float k_arp_semi[4][4] = {
        { 0.0f, 7.0f, 12.0f, 7.0f },
        { 0.0f, 3.0f, 7.0f, 12.0f },
        { 0.0f, 4.0f, 7.0f, 12.0f },
        { -12.0f, 0.0f, 7.0f, 12.0f },
    };

    float pk_d = 0.0f, pk_w = 0.0f;

    /* ── Per-Sample Core Synth Engine ────────────────────────────────────── */
    for (size_t i = 0; i < nframes; i++) {
        float mono = 0.5f * (in_l[i] + in_r[i]) * in_gain;

        /* 2-stage 75 Hz HPF (removes sub-bass thump & rumble cleanly without mud) */
        float hpf1 = 0.9902f * (s_hpf_y1 + mono - s_hpf_x1);
        s_hpf_x1 = mono;
        s_hpf_y1 = hpf1;
        float hpf = 0.9902f * (s_hpf2_y1 + hpf1 - s_hpf2_x1);
        s_hpf2_x1 = hpf1;
        s_hpf2_y1 = hpf;

        /* Gentle low-string balance trim (-3.5 dB below ~190 Hz on synth input so
         * low E/A/D strings match high strings without buzzing or overloading shapers) */
        s_bass_lp += 0.024f * (hpf - s_bass_lp);
        float balanced = hpf - 0.38f * s_bass_lp;

        /* Ripple-free 2-stage envelope follower (eliminates 164 Hz buzz on low E2!) */
        float ax = fabsf(balanced);
        s_env_fast   += (ax > s_env_fast ? 0.014f : 0.0005f) * (ax - s_env_fast);
        s_env_smooth += 0.0018f * (s_env_fast - s_env_smooth); /* ~11.5 ms silky DC envelope */
        s_env_slow   += (ax > s_env_slow ? 0.003f : 0.00016f) * (ax - s_env_slow);

        /* Soft hysteresis noise gate (driven by ripple-free s_env_smooth) */
        if (gate_thr < 1e-4f) {
            s_gate_gain = 1.0f;
        } else {
            float gt = (s_env_smooth > gate_thr) ? 1.0f : ((s_env_smooth < gate_thr * 0.45f) ? 0.0f : s_gate_gain);
            s_gate_gain += (gt > s_gate_gain ? 0.025f : 0.0005f) * (gt - s_gate_gain);
        }

        float dry = hpf * s_gate_gain;
        dry_buf[i] = dry;

        /* Sustain compressor on bass-balanced signal (feeds all 56 synth engines at strong level) */
        float tgt_g = (s_env_slow > 0.03f) ? (0.48f / (s_env_slow + 0.03f)) : 5.2f;
        if (tgt_g > 5.5f) tgt_g = 5.5f;
        s_comp_gain += 0.0025f * (tgt_g - s_comp_gain);
        float sus = fast_tanh(balanced * s_gate_gain * s_comp_gain);

        /* Slow-Gear bowed swell envelope */
        float sw_ctl = (eng == 20 || eng == 40 || eng == 41) ? p0 :
                       ((eng == 44 || eng == 45) ? p2 : p1);
        float sw_atk = 0.00003f + (1.0f - sw_ctl) * 0.00055f;
        if (s_env_smooth > gate_thr * 1.5f + 0.004f) {
            s_swell_env += sw_atk * (1.0f - s_swell_env);
        } else {
            s_swell_env += 0.002f * (0.0f - s_swell_env);
        }

        /* Analog -1 / -2 Oct Frequency Divider (hysteresis + ripple-free s_env_smooth) */
        s_sub_lp += 0.036f * (sus - s_sub_lp);
        if (!s_sub_hi && s_sub_lp > 0.028f) {
            s_sub_hi = true;
            s_sub1_ff = -s_sub1_ff;
            if (s_sub1_ff > 0.0f) s_sub2_ff = -s_sub2_ff;
        } else if (s_sub_hi && s_sub_lp < -0.028f) {
            s_sub_hi = false;
        }
        s_sub1_sm += 0.032f * (s_sub1_ff * s_env_smooth * 2.5f - s_sub1_sm);
        s_sub2_sm += 0.020f * (s_sub2_ff * s_env_smooth * 2.3f - s_sub2_sm);
        float sub1 = fast_tanh(s_sub1_sm) * s_gate_gain;
        float sub2 = fast_tanh(s_sub2_sm) * s_gate_gain;

        /* Advance Master LFO */
        const float inv_sr = 1.0f / s_sr;
        s_lfo_ph += lfo_rate * inv_sr;
        if (s_lfo_ph >= 1.0f) {
            s_lfo_ph -= 1.0f;
            s_step_idx = (uint8_t)((s_step_idx + 1u) & 7u);
            s_sh_val = next_rand01();
        }
        float lfo_sin = p4_fast_sin_turns(s_lfo_ph);
        s_sh_sm += (0.002f + (1.0f - p3) * 0.08f) * (s_sh_val - s_sh_sm);

        /* Record dry into internal SRAM grain buffer for reverse cloud (when not frozen) */
        if (s_grain_l && !freeze && eng == 21) {
            float cl = clampf(dry, -1.0f, 1.0f);
            s_grain_l[s_grain_wr & GRAIN_BUF_MSK] = (int16_t)(cl * 32767.0f);
            s_grain_wr++;
        }

        /* 15-bit NES/Atari LFSR shift register + pick-attack noise trigger */
        if ((i & 3u) == 0) {
            uint16_t bit = ((s_lfsr >> 0) ^ (s_lfsr >> 1)) & 1u;
            s_lfsr = (uint16_t)((s_lfsr >> 1) | (bit << 14));
        }
        float lfsr_nz = (s_lfsr & 1u) ? 1.0f : -1.0f;
        if (s_env_fast > s_prev_env_fast + 0.015f) {
            s_chip_atk_env = 1.0f;
        }
        s_prev_env_fast = s_env_fast;
        s_chip_atk_env *= (0.9965f + p1 * 0.0032f);

        /* Stepped 4-bit NES Triangle Sub-Octave wave */
        s_tri_acc += (s_sub1_ff > 0.0f ? 0.028f : -0.028f);
        if (s_tri_acc >  1.0f) s_tri_acc =  1.0f;
        if (s_tri_acc < -1.0f) s_tri_acc = -1.0f;
        float nes_tri = (float)(int32_t)(s_tri_acc * 7.5f + (s_tri_acc >= 0.0f ? 0.5f : -0.5f))
                      * (1.0f / 7.5f) * clampf(s_env_smooth * 4.0f, 0.0f, 1.0f) * s_gate_gain;

        /* Use ripple-free envelope for all downstream synth & chiptune modulation */
        const float env_mod = s_env_smooth;
        const bool ctrl_tick = ((i & 7u) == 0);

        float sl = dry, sr = dry;

        switch (eng) {
        /* ── BANK 1: ANALOG SYNTHS ── */
        case 0: { /* LADDER SUB */
            float sig = p0 * sub1 + p1 * sub2 + 0.30f * sus;
            if (ctrl_tick) {
                float fc = 90.0f * fast_pow2_base(6.0223678f, clampf(p2 * 0.85f + env_mod * 1.4f, 0.02f, 0.98f));
                p4_moog_set(&s_moog_l, fc, p3 * 0.85f, 1.4f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 1: { /* POLY SAW V */
            float oct_up = (fabsf(sus) - env_mod * 0.55f) * 1.5f;
            float sig = sus * 0.65f + oct_up * p1 * 0.75f + sub1 * 0.25f;
            if (ctrl_tick) {
                float fc = 180.0f * fast_pow2_base(5.5849625f, clampf(p2 * 0.9f + env_mod * 0.6f, 0.04f, 0.98f));
                p4_svf_set(&s_svf_a, fc, 1.2f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 2: { /* PWM ENSEMBLE */
            float thresh = (p0 - 0.5f) * 0.45f + lfo_sin * 0.12f;
            float pwm = fast_tanh((sus - thresh) * 5.0f) * env_mod * 2.2f;
            float sig = (pwm * 0.75f + sus * 0.35f) * (1.0f - p1 * 0.85f + p1 * 0.85f * s_swell_env);
            if (ctrl_tick) {
                float fc = 200.0f * fast_pow2_base(5.3923174f, clampf(p2, 0.04f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.35f, 1.2f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 3: { /* BRASS SWELL */
            float sig = (sus * 0.6f + sub1 * 0.45f + (fabsf(sus) - env_mod * 0.5f) * 0.5f) * s_swell_env;
            if (ctrl_tick) {
                float fc = 120.0f * fast_pow2_base(5.7813597f, clampf(p2 * 0.7f + s_swell_env * p1 * 0.7f, 0.03f, 0.98f));
                p4_moog_set(&s_moog_l, fc, p3 * 0.78f, 1.3f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 4: { /* ACID SQUELCH */
            float sig = fast_tanh((sus * 0.75f + sub1 * 0.55f) * (1.2f + p1 * 3.0f));
            if (ctrl_tick) {
                float fc = 110.0f * fast_pow2_base(5.9068906f, clampf(p2 * 0.75f + env_mod * p0 * 2.4f, 0.02f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.25f + p3 * 0.68f, 1.8f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 5: { /* WEST FOLD LPG */
            if (ctrl_tick) {
                float lpg = clampf(env_mod * (1.5f + p2 * 3.5f), 0.02f, 1.0f);
                float fc = 150.0f * fast_pow2_base(5.6438562f, lpg);
                p4_svf_set(&s_svf_a, fc, 0.8f + p3 * 4.5f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sus, P4_SVF_LP);
            break;
        }
        case 6: { /* DUAL-FILT LEAD */
            float drv = fast_tanh((sus + sub1 * 0.4f) * (1.0f + p3 * 2.8f));
            if (ctrl_tick) {
                float hp_fc = 80.0f * fast_pow2_base(4.0f, p0);
                float lp_fc = 220.0f * fast_pow2_base(5.3219281f, clampf(p1 * 0.8f + env_mod * p2 * 1.8f, 0.03f, 0.98f));
                p4_svf_set(&s_svf_a, hp_fc, 2.2f);
                p4_svf_set(&s_svf_b, lp_fc, 2.6f);
            }
            float x1 = p4_svf_process(&s_svf_a, drv, P4_SVF_HP);
            sl = sr = p4_svf_process(&s_svf_b, x1, P4_SVF_LP);
            break;
        }
        case 7: { /* DRAWBAR ORGAN */
            float sig = sus * 0.55f + sub1 * p0 * 0.65f;
            if (ctrl_tick) {
                float fc = 450.0f * fast_pow2_base(4.1699250f, p3);
                p4_svf_set(&s_svf_a, fc, 0.8f);
            }
            float y = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            float pan = 0.5f + 0.35f * lfo_sin;
            sl = y * (0.65f + 0.35f * pan);
            sr = y * (0.65f + 0.35f * (1.0f - pan));
            break;
        }

        /* ── BANK 2: ENVELOPE, FILTER & FORMANT SYNTHS ── */
        case 8: { /* FUNK ENV WAH */
            if (ctrl_tick) {
                float fc = 140.0f * fast_pow2_base(5.1699250f, clampf(p1 * 0.65f + env_mod * p0 * 3.2f, 0.03f, 0.98f));
                float q = 1.0f + p2 * 6.5f;
                p4_svf_set(&s_svf_a, fc, q);
                p4_svf_set(&s_svf_b, fc, q);
            }
            float lp = p4_svf_process(&s_svf_a, sus, P4_SVF_LP);
            float bp = p4_svf_process(&s_svf_b, sus, P4_SVF_BP);
            sl = sr = (1.0f - p3) * lp + p3 * bp * 1.6f;
            break;
        }
        case 9: { /* TALKBOX VOWEL */
            if (ctrl_tick) {
                float vpos = clampf(p0 * 4.0f + env_mod * p1 * 5.0f, 0.0f, 3.99f);
                int vi = (int)vpos;
                float vf = vpos - (float)vi;
                float f1 = k_vf1[vi] + vf * (k_vf1[vi + 1] - k_vf1[vi]);
                float f2 = k_vf2[vi] + vf * (k_vf2[vi + 1] - k_vf2[vi]);
                float q = 2.5f + p2 * 7.0f;
                p4_svf_set(&s_svf_a, f1, q);
                p4_svf_set(&s_svf_b, f2, q);
            }
            float drv = fast_tanh(sus * (1.0f + p3 * 2.5f));
            sl = sr = (p4_svf_process(&s_svf_a, drv, P4_SVF_BP) +
                       p4_svf_process(&s_svf_b, drv, P4_SVF_BP) * 0.85f) * 1.6f;
            break;
        }
        case 10: { /* STEP FILTER 8 */
            if (ctrl_tick) {
                int pat = (int)(p3 * 3.99f);
                float stv = k_step_pat[pat][s_step_idx];
                float fc = 140.0f * fast_pow2_base(5.5849625f, clampf(0.15f + stv * p1 * 0.82f, 0.03f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.25f + p2 * 0.65f, 1.3f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sus + sub1 * 0.35f);
            break;
        }
        case 11: { /* LFO WOBBLE */
            if (ctrl_tick) {
                float mod = 0.5f + 0.5f * lfo_sin;
                float fc = 95.0f * fast_pow2_base(5.7004397f, clampf(0.10f + mod * p1 * 0.85f, 0.02f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.25f + p3 * 0.65f, 1.5f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sus * 0.55f + sub1 * p2 * 0.85f);
            break;
        }
        case 12: { /* SAMPLE & HOLD */
            if (ctrl_tick) {
                float fc = 140.0f * fast_pow2_base(5.4918531f, clampf(0.10f + s_sh_sm * p1 * 0.88f, 0.03f, 0.98f));
                p4_svf_set(&s_svf_a, fc, 1.5f + p2 * 7.5f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sus + sub1 * 0.25f, P4_SVF_BP) * 1.8f;
            break;
        }
        case 13: { /* CHOIR FORMANT */
            if (ctrl_tick) {
                float vpos = clampf(p0 * 4.0f + lfo_sin * 0.5f, 0.0f, 3.99f);
                int vi = (int)vpos;
                float vf = vpos - (float)vi;
                float f1 = k_vf1[vi] + vf * (k_vf1[vi + 1] - k_vf1[vi]);
                float f2 = k_vf2[vi] + vf * (k_vf2[vi + 1] - k_vf2[vi]);
                p4_svf_set(&s_svf_a, f1, 4.5f);
                p4_svf_set(&s_svf_b, f2, 5.0f);
                p4_svf_set(&s_svf_c, 2600.0f + p3 * 1200.0f, 3.0f);
            }
            float sig = sus * (1.0f - p1 * 0.85f + p1 * 0.85f * s_swell_env);
            float y = p4_svf_process(&s_svf_a, sig, P4_SVF_BP) +
                      p4_svf_process(&s_svf_b, sig, P4_SVF_BP) * 0.8f +
                      p4_svf_process(&s_svf_c, sig, P4_SVF_BP) * (0.35f * p3);
            sl = sr = y * 1.7f;
            break;
        }
        case 14: { /* COMB SITAR */
            if (s_comb_buf) {
                float hz = 55.0f * fast_pow2_base(3.0f, p0);
                uint32_t dlen = (uint32_t)(s_sr / hz);
                if (dlen < 16U) dlen = 16U;
                if (dlen >= COMB_BUF_LEN - 2U) dlen = COMB_BUF_LEN - 2U;
                float rd = s_comb_buf[(s_comb_wr - dlen) & COMB_BUF_MSK];
                s_comb_lp += (0.15f + (1.0f - p2) * 0.75f) * (rd - s_comb_lp);
                float fb = 0.45f + p1 * 0.48f;
                float wrv = fast_tanh(dry * 0.7f + s_comb_lp * fb);
                s_comb_buf[s_comb_wr & COMB_BUF_MSK] = wrv;
                s_comb_wr++;
                sl = sr = wrv * (0.6f + p3 * 0.5f);
            }
            break;
        }
        case 15: { /* PHASER SYNTH */
            if (ctrl_tick) {
                float fc = 300.0f * fast_pow2_base(4.0f, clampf(0.5f + 0.45f * lfo_sin, 0.05f, 0.95f));
                p4_svf_set(&s_svf_a, fc, 2.0f + p3 * 4.0f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sus, P4_SVF_NOTCH);
            break;
        }

        /* ── BANK 3: PITCH, SHIMMER & GRANULAR (block pitch runs after loop) ── */
        case 16: /* ANGEL SHIMMER */
        case 17: /* CRYSTAL FIFTHS */
        case 18: /* BARITONE -12 */
        case 19: /* MICROPITCH 12S */
        case 23: /* ARP PITCH STEP */
            sl = sr = sus;
            break;
        case 20: { /* VIOLIN SWELL */
            sl = sr = sus * s_swell_env;
            break;
        }
        case 21: { /* REVERSE CLOUD */
            if (s_grain_l) {
                float glen = 4800.0f + p0 * 9600.0f; /* 100..300 ms */
                s_rev_phase += 1.0f / glen;
                if (s_rev_phase >= 1.0f) s_rev_phase -= 1.0f;
                float p_b = s_rev_phase + 0.5f;
                if (p_b >= 1.0f) p_b -= 1.0f;
                float w_a = 0.5f - 0.5f * p4_fast_cos_turns(s_rev_phase);
                float w_b = 1.0f - w_a;
                uint32_t off_a = (uint32_t)((1.0f - s_rev_phase) * glen) + 64U;
                uint32_t off_b = (uint32_t)((1.0f - p_b) * glen) + 64U;
                float ga = (float)s_grain_l[(s_grain_wr - off_a) & GRAIN_BUF_MSK] * (1.0f / 32768.0f);
                float gb = (float)s_grain_l[(s_grain_wr - off_b) & GRAIN_BUF_MSK] * (1.0f / 32768.0f);
                float rev = ga * w_a + gb * w_b;
                if (ctrl_tick) {
                    float fc = 400.0f * fast_pow2_base(4.5849625f, p1);
                    p4_svf_set(&s_svf_a, fc, 0.9f);
                }
                float f = p4_svf_process(&s_svf_a, rev, P4_SVF_LP);
                sl = f; sr = f * 0.92f + gb * w_b * 0.25f;
            }
            break;
        }
        case 22: { /* FREEZE DRONE */
            if (s_grain_l && s_grain_r) {
                const float glen = 12000.0f; /* 250 ms smooth Hann grain */
                s_frz_phase += (1.0f / 12000.0f);
                if (s_frz_phase >= 1.0f) s_frz_phase -= 1.0f;
                float pb = s_frz_phase + 0.5f;
                if (pb >= 1.0f) pb -= 1.0f;
                float wa = 0.5f - 0.5f * p4_fast_cos_turns(s_frz_phase);
                float wb = 1.0f - wa;
                uint32_t base = freeze ? s_frz_start : ((s_grain_wr - 14000U) & GRAIN_BUF_MSK);
                float gl = ((float)s_grain_l[(base + (uint32_t)(s_frz_phase * glen)) & GRAIN_BUF_MSK] * wa +
                            (float)s_grain_l[(base + (uint32_t)(pb * glen)) & GRAIN_BUF_MSK] * wb) * (1.0f / 32768.0f);
                if (ctrl_tick) {
                    float fc = 180.0f * fast_pow2_base(5.3923174f, clampf(p1 + lfo_sin * p2 * 0.22f, 0.04f, 0.98f));
                    p4_moog_set(&s_moog_l, fc, 0.35f, 1.1f);
                }
                float pad = p4_moog_process(&s_moog_l, gl * (1.2f + p0));
                sl = sr = freeze ? (pad * 0.85f + dry * 0.55f) : (pad * p0 + dry * s_swell_env * 0.5f);
            }
            break;
        }

        /* ── BANK 4: MODULATION, RING, LO-FI & SCI-FI ── */
        case 24: { /* RINGMOD BELLS */
            float hz = 65.0f * fast_pow2_base(5.0f, clampf(p0 + env_mod * p1 * 0.7f + lfo_sin * p2 * 0.12f, 0.0f, 1.0f));
            s_car_ph += hz * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            float cs = p4_fast_sin_turns(s_car_ph);
            float cc = p4_fast_cos_turns(s_car_ph);
            if (ctrl_tick) {
                float fc = 300.0f * fast_pow2_base(4.8073549f, p3);
                p4_svf_set(&s_svf_a, fc, 0.9f);
                p4_svf_set(&s_svf_b, fc, 0.9f);
            }
            float rl = p4_svf_process(&s_svf_a, sus * cs * 1.4f, P4_SVF_LP);
            float rr = p4_svf_process(&s_svf_b, sus * cc * 1.4f, P4_SVF_LP);
            sl = rl; sr = rr;
            break;
        }
        case 25: { /* FREQ SHIFTER (Quadrature Bode-style) */
            float max_hz = 12.0f + p1 * 380.0f;
            float hz = (p0 - 0.5f) * 2.0f * max_hz;
            s_car_ph += hz * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            if (s_car_ph <  0.0f) s_car_ph += 1.0f;
            /* 2-stage all-pass 90-deg Hilbert approximation */
            float ap1 = 0.6923878f * (sus - s_hilb_z[1]) + s_hilb_z[0];
            s_hilb_z[0] = sus; s_hilb_z[1] = ap1;
            float ap2 = 0.9360654f * (sus - s_hilb_z[3]) + s_hilb_z[2];
            s_hilb_z[2] = sus; s_hilb_z[3] = ap2;
            float c = p4_fast_cos_turns(s_car_ph);
            float s = p4_fast_sin_turns(s_car_ph);
            sl = ap1 * c - ap2 * s;
            sr = ap1 * c + ap2 * s * p3;
            break;
        }
        case 26: /* JET FLANGER TZ (block processed below) */
        case 28: /* VINYL LO-FI */
            sl = sr = sus;
            break;
        case 27: { /* ROTARY CAB */
            float drv = fast_tanh(sus * (1.0f + p2 * 2.2f));
            float rate = 0.8f + p0 * 6.5f;
            s_car_ph += rate * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            float horn = p4_fast_sin_turns(s_car_ph);
            float drum = p4_fast_sin_turns(s_car_ph * 0.65f);
            if (ctrl_tick) p4_svf_set(&s_svf_a, 800.0f, 0.7f);
            float lo = p4_svf_process(&s_svf_a, drv, P4_SVF_LP);
            float hi = drv - lo;
            float dp = p3 * 0.45f;
            sl = lo * (1.0f + dp * drum) + hi * p1 * 1.4f * (1.0f + dp * horn);
            sr = lo * (1.0f - dp * drum) + hi * p1 * 1.4f * (1.0f - dp * horn);
            break;
        }
        case 29: { /* PULSE 8-BIT */
            float sq = (sus > 0.015f ? 0.55f : (sus < -0.015f ? -0.55f : 0.0f)) * s_gate_gain;
            float sig = sq * 0.7f + sub1 * p1 * 0.65f;
            if (ctrl_tick) {
                float fc = 350.0f * fast_pow2_base(4.5849625f, p3);
                p4_svf_set(&s_svf_a, fc, 1.2f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 30: { /* STEREO CHOPPER */
            float tri = 2.0f * fabsf(2.0f * s_lfo_ph - 1.0f) - 1.0f;
            float sq  = (s_lfo_ph < 0.5f) ? 1.0f : -1.0f;
            float wv  = (1.0f - p2) * lfo_sin + p2 * (0.5f * tri + 0.5f * sq);
            float ml  = 1.0f - p1 * (0.5f + 0.5f * wv);
            float mr  = 1.0f - p1 * (0.5f + 0.5f * (wv * (1.0f - 2.0f * p3)));
            sl = sus * ml;
            sr = sus * mr;
            break;
        }
        case 31: { /* STUDIO CLEAN */
            if (ctrl_tick) p4_svf_set(&s_svf_a, 240.0f, 0.7f);
            float lo = p4_svf_process(&s_svf_a, dry, P4_SVF_LP);
            float hi = dry - lo;
            float sig = dry * (1.0f - p0 * 0.5f) + sus * (p0 * 0.5f);
            sig += lo * (p3 - 0.5f) * 0.7f + hi * (p2 - 0.5f) * 0.8f;
            sl = sr = sig;
            break;
        }

        /* ── BANK 5: CLASSIC CHIPTUNE SOUND CHIPS (32..39) ── */
        case 32: { /* PULSE 2A-03 */
            float duty_thr = -0.35f + p0 * 0.70f;
            float env_q = (float)(int32_t)(clampf(env_mod * 4.0f, 0.0f, 1.0f) * 15.0f) * (1.0f / 15.0f);
            float pulse = ((sus > duty_thr) ? 0.65f : -0.65f) * env_q * s_gate_gain;
            float sig = pulse * 0.75f + nes_tri * p1 * 0.75f;
            if (ctrl_tick) {
                float fc = 600.0f * fast_pow2_base(4.1699250f, p3);
                p4_svf_set(&s_svf_a, fc, 0.85f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 33: { /* POCKET DMG-01 */
            float duty_thr = lfo_sin * p0 * 0.42f;
            float steps_q = 4.0f + (1.0f - p2) * 12.0f;
            float env_q = (float)(int32_t)(clampf(env_mod * 4.5f, 0.0f, 1.0f) * steps_q) / steps_q;
            float pulse = ((sus > duty_thr) ? 0.62f : -0.62f) * env_q * s_gate_gain;
            float wave4 = (float)(int32_t)(fast_tanh(sus * 2.2f + nes_tri * 0.8f) * 7.5f) * (1.0f / 7.5f);
            float sig = pulse * (1.0f - p1 * 0.5f) + wave4 * p1 * 0.85f;
            if (ctrl_tick) {
                float fc = 550.0f * fast_pow2_base(4.0f, p3);
                p4_svf_set(&s_svf_a, fc, 1.1f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 34: { /* SILICON 6581 */
            float pwm_thr = (p0 - 0.5f) * 0.6f + lfo_sin * 0.18f;
            float pulse = fast_tanh((sus - pwm_thr) * 7.0f) * clampf(env_mod * 3.5f, 0.0f, 1.0f);
            float saw = fast_tanh(sus * 3.0f) + (fabsf(sus) - env_mod * 0.5f) * 0.9f;
            float sig = (pulse * 0.55f + saw * 0.45f + nes_tri * p3 * 0.65f) * s_gate_gain;
            if (ctrl_tick) {
                float fc = 140.0f * fast_pow2_base(5.7004397f, clampf(p1 * 0.8f + env_mod * 1.1f, 0.03f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.2f + p2 * 0.72f, 1.6f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 35: { /* FM CHIP 2612 */
            float car_hz = 110.0f * fast_pow2_base(3.5849625f, p1);
            s_car_ph += car_hz * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            float fm = p4_fast_sin_rad(s_car_ph * 2.0f * M_PI + sus * (1.2f + p0 * 6.5f)) * clampf(env_mod * 4.0f, 0.0f, 1.0f);
            float sig = (fm * 0.75f + sus * 0.35f) * s_gate_gain;
            float q = 32.0f + (1.0f - p2) * 224.0f;
            sig = (float)(int32_t)(sig * q) / q;
            if (ctrl_tick) {
                float fc = 500.0f * fast_pow2_base(4.3219281f, p3);
                p4_svf_set(&s_svf_a, fc, 1.0f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 36: { /* POLY LFSR-8 */
            float sq = ((sus > 0.0f) ? 0.58f : -0.58f) * clampf(env_mod * 3.8f, 0.0f, 1.0f) * s_gate_gain;
            float poly = sq * (1.0f - p0 * 0.65f + p0 * 0.65f * lfsr_nz);
            float sig = poly * 0.65f + sub1 * p1 * 0.65f + sub2 * p2 * 0.55f;
            if (ctrl_tick) {
                float fc = 450.0f * fast_pow2_base(4.3219281f, p3);
                p4_svf_set(&s_svf_a, fc, 1.4f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 37: { /* BRR ECHO 700 */
            float sig = sus * (1.0f - p3 * 0.75f + p3 * 0.75f * s_swell_env);
            if (ctrl_tick) {
                float fc = 900.0f * fast_pow2_base(3.3219281f, p1);
                p4_svf_set(&s_svf_a, fc, 0.75f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 38: { /* ARCADE 60HZ */
            float duty_thr = -0.30f + p2 * 0.60f;
            float sq = ((sus > duty_thr) ? 0.62f : -0.62f) * clampf(env_mod * 3.8f, 0.0f, 1.0f) * s_gate_gain;
            if (ctrl_tick) {
                float fc = 550.0f * fast_pow2_base(4.3219281f, p3);
                p4_svf_set(&s_svf_a, fc, 1.0f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sq, P4_SVF_LP);
            break;
        }
        case 39: { /* LASER LFSR-NZ */
            float sq = ((sus > 0.0f) ? 0.60f : -0.60f) * clampf(env_mod * 3.8f, 0.0f, 1.0f) * s_gate_gain;
            float nz = lfsr_nz * s_chip_atk_env * p0 * 0.55f * s_gate_gain;
            float sig = sq * 0.65f + nz + nes_tri * p2 * 0.70f;
            if (ctrl_tick) {
                float fc = 500.0f * fast_pow2_base(4.4594316f, p3);
                p4_svf_set(&s_svf_a, fc, 1.2f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }

        /* ── BANK 6: LUSH / AMBIENT SYNTHS (40..47) ── */
        case 40: { /* EVENT HORIZON */
            float sig = (sus * 0.70f + sub1 * p2 * 0.55f) * s_swell_env;
            if (ctrl_tick) {
                float fc = 180.0f * fast_pow2_base(4.8073549f, clampf(p1 * 0.85f + s_swell_env * 0.25f, 0.04f, 0.96f));
                p4_moog_set(&s_moog_l, fc, 0.28f, 1.1f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 41: { /* ETHEREAL BLOOM */
            float sig = sus * s_swell_env;
            if (ctrl_tick) {
                float fc = 400.0f * fast_pow2_base(4.4594316f, p3);
                p4_svf_set(&s_svf_a, fc, 0.8f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sig, P4_SVF_LP);
            break;
        }
        case 42: { /* SOLAR WIND */
            if (ctrl_tick) {
                float f1 = 260.0f * fast_pow2_base(3.8073549f, clampf(0.5f + 0.42f * lfo_sin * p1, 0.04f, 0.96f));
                float f2 = 620.0f * fast_pow2_base(3.5849625f, clampf(0.5f - 0.42f * lfo_sin * p1, 0.04f, 0.96f));
                p4_svf_set(&s_svf_a, f1, 2.2f);
                p4_svf_set(&s_svf_b, f2, 2.2f);
            }
            float sig = sus * 0.7f + sub1 * p3 * 0.45f;
            sl = p4_svf_process(&s_svf_a, sig, P4_SVF_LP) * (0.65f + p2 * 0.35f);
            sr = p4_svf_process(&s_svf_b, sig, P4_SVF_LP) * (0.65f + p2 * 0.35f);
            break;
        }
        case 43: { /* GLASS MARIMBA */
            if (ctrl_tick) {
                float fc = 650.0f * fast_pow2_base(4.0f, p2);
                p4_svf_set(&s_svf_a, fc, 1.4f + p1 * 3.5f);
            }
            float chime = p4_svf_process(&s_svf_a, dry, P4_SVF_BP) * 1.15f + dry * 0.45f;
            sl = sr = chime;
            break;
        }
        case 44: { /* TAPE MEMORY */
            float sig = sus * (1.0f - p2 * 0.8f + p2 * 0.8f * s_swell_env);
            if (ctrl_tick) {
                float fc = 260.0f * fast_pow2_base(4.5849625f, clampf(p1 + lfo_sin * p0 * 0.14f, 0.04f, 0.96f));
                p4_moog_set(&s_moog_l, fc, 0.22f, 1.15f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 45: { /* DEEP OCEAN SUB */
            float sig = (sub1 * p0 * 0.85f + sub2 * p0 * 0.30f + sus * 0.28f) *
                        (1.0f - p2 * 0.75f + p2 * 0.75f * s_swell_env);
            if (ctrl_tick) {
                float fc = 110.0f * fast_pow2_base(4.5849625f, clampf(p1 + lfo_sin * p3 * 0.18f, 0.03f, 0.95f));
                p4_moog_set(&s_moog_l, fc, 0.30f, 1.1f);
            }
            float y = p4_moog_process(&s_moog_l, sig);
            float pan = 0.5f + 0.32f * lfo_sin * p3;
            sl = y * (0.68f + 0.32f * pan);
            sr = y * (0.68f + 0.32f * (1.0f - pan));
            break;
        }
        case 46: { /* CELESTIAL CHOIR */
            float sig = sus * (1.0f - p1 * 0.85f + p1 * 0.85f * s_swell_env);
            if (ctrl_tick) {
                float vpos = clampf(p0 * 4.0f + lfo_sin * 0.45f, 0.0f, 3.99f);
                int vi = (int)vpos;
                float vf = vpos - (float)vi;
                float f1 = k_vf1[vi] + vf * (k_vf1[vi + 1] - k_vf1[vi]);
                float f2 = k_vf2[vi] + vf * (k_vf2[vi + 1] - k_vf2[vi]);
                p4_svf_set(&s_svf_a, f1, 4.0f);
                p4_svf_set(&s_svf_b, f2, 4.5f);
            }
            sl = sr = (p4_svf_process(&s_svf_a, sig, P4_SVF_BP) +
                       p4_svf_process(&s_svf_b, sig, P4_SVF_BP) * 0.85f) * 1.45f;
            break;
        }
        case 47: { /* CLOUD FREEZE */
            if (s_grain_l && s_grain_r) {
                const float glen = 12000.0f; /* 250 ms lush cloud grain */
                s_frz_phase += (1.0f / 12000.0f);
                if (s_frz_phase >= 1.0f) s_frz_phase -= 1.0f;
                float pb = s_frz_phase + 0.5f;
                if (pb >= 1.0f) pb -= 1.0f;
                float wa = 0.5f - 0.5f * p4_fast_cos_turns(s_frz_phase);
                float wb = 1.0f - wa;
                uint32_t base = freeze ? s_frz_start : ((s_grain_wr - 14000U) & GRAIN_BUF_MSK);
                float gl = ((float)s_grain_l[(base + (uint32_t)(s_frz_phase * glen)) & GRAIN_BUF_MSK] * wa +
                            (float)s_grain_l[(base + (uint32_t)(pb * glen)) & GRAIN_BUF_MSK] * wb) * (1.0f / 32768.0f);
                if (ctrl_tick) {
                    float fc = 200.0f * fast_pow2_base(5.1699250f, clampf(p1 + lfo_sin * p3 * 0.25f, 0.04f, 0.96f));
                    p4_moog_set(&s_moog_l, fc, 0.30f, 1.1f);
                }
                float pad = p4_moog_process(&s_moog_l, gl * (1.1f + p0 * 0.9f));
                sl = sr = freeze ? (pad * 0.85f + dry * 0.55f) : (pad * p0 + dry * 0.45f);
            }
            break;
        }

        /* ── BANK 7: INDUSTRIAL / DARK SYNTHS (48..55) ── */
        case 48: { /* IRON SAW GRIND */
            float asym = fast_tanh((sus + 0.18f * fabsf(sus)) * (1.6f + p0 * 3.5f));
            float sig = asym * 0.72f + sub1 * p1 * 0.65f;
            if (ctrl_tick) {
                float fc = 140.0f * fast_pow2_base(5.5849625f, clampf(p2 * 0.85f + env_mod * 1.1f, 0.03f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.20f + p3 * 0.70f, 1.9f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 49: { /* CYBERPUNK BASS */
            float car_hz = 55.0f + lfo_sin * p2 * 18.0f;
            s_car_ph += car_hz * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            float fm = p4_fast_sin_rad(s_car_ph * 2.0f * M_PI + sus * (1.5f + p0 * 5.0f)) * clampf(env_mod * 3.5f, 0.0f, 1.0f);
            float sig = (fm * 0.55f + sub1 * p1 * 0.75f + sus * 0.35f) * s_gate_gain;
            if (ctrl_tick) {
                float fc = 110.0f * fast_pow2_base(5.4594316f, clampf(p3 * 0.85f + lfo_sin * p2 * 0.25f, 0.03f, 0.97f));
                p4_moog_set(&s_moog_l, fc, 0.48f, 1.7f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 50: { /* METAL RING */
            float hz = 90.0f * fast_pow2_base(4.8073549f, p0);
            s_car_ph += hz * inv_sr;
            if (s_car_ph >= 1.0f) s_car_ph -= 1.0f;
            float cs = p4_fast_sin_turns(s_car_ph);
            float cc = p4_fast_cos_turns(s_car_ph);
            float drv = fast_tanh(sus * (1.2f + p3 * 3.2f));
            if (ctrl_tick) {
                float fc = 350.0f * fast_pow2_base(4.0f, p2);
                p4_svf_set(&s_svf_a, fc, 1.2f + p2 * 4.0f);
                p4_svf_set(&s_svf_b, fc, 1.2f + p2 * 4.0f);
            }
            sl = p4_svf_process(&s_svf_a, drv * cs * 1.25f, P4_SVF_LP);
            sr = p4_svf_process(&s_svf_b, drv * cc * 1.25f, P4_SVF_LP);
            break;
        }
        case 51: { /* STATIC GATE */
            float drv = fast_tanh(sus * (1.5f + p3 * 3.0f));
            float st = lfsr_nz * clampf(env_mod * 2.6f, 0.0f, 1.0f) * p0 * 0.60f * s_gate_gain;
            float sig = drv * 0.60f + sub1 * p1 * 0.65f + st;
            if (ctrl_tick) {
                float fc = 240.0f * fast_pow2_base(5.0f, p2);
                p4_moog_set(&s_moog_l, fc, 0.45f, 1.6f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sig);
            break;
        }
        case 52: { /* DISTORTED ACID */
            if (ctrl_tick) {
                float fc = 110.0f * fast_pow2_base(5.8073549f, clampf(p2 * 0.75f + env_mod * p1 * 2.4f, 0.02f, 0.98f));
                p4_moog_set(&s_moog_l, fc, 0.25f + p3 * 0.68f, 2.2f);
            }
            sl = sr = p4_moog_process(&s_moog_l, sus + sub1 * 0.45f);
            break;
        }
        case 53: { /* MACHINE STUTTER (click-free 0.5 ms ramped industrial chopper) */
            float gate_sq = (s_lfo_ph < 0.5f) ? 1.0f : (1.0f - p3);
            s_stutter_sm += 0.045f * (gate_sq - s_stutter_sm);
            float sig = (sus * 0.70f + sub1 * p2 * 0.65f) * s_stutter_sm;
            sl = sr = fast_tanh(sig * 1.8f);
            break;
        }
        case 54: { /* SUB-ZERO DRONE */
            float drv = fast_tanh((sus * 0.50f + sub1 * 0.55f + sub2 * p0 * 0.75f) * (1.0f + p3 * 2.5f));
            if (ctrl_tick) {
                float fc = 120.0f * fast_pow2_base(4.9068906f, p2);
                p4_moog_set(&s_moog_l, fc, 0.40f, 1.4f);
            }
            sl = sr = p4_moog_process(&s_moog_l, drv);
            break;
        }
        case 55: { /* GLITCH BITFOLD */
            if (ctrl_tick) {
                float fc = 220.0f * fast_pow2_base(4.5849625f, clampf(0.12f + s_sh_sm * p3 * 0.85f, 0.04f, 0.96f));
                p4_svf_set(&s_svf_a, fc, 2.5f + p3 * 4.0f);
            }
            sl = sr = p4_svf_process(&s_svf_a, sus, P4_SVF_NOTCH);
            break;
        }
        default:
            sl = sr = dry;
            break;
        }

        wet_l[i] = sl;
        wet_r[i] = sr;
    }

    /* ── Block-Level Studio FX Stages per Engine ─────────────────────────── */
    if (eng == 1 || eng == 5 || eng == 48 || eng == 52 || eng == 55) {
        float drv = (eng == 55) ? (1.4f + p1 * 5.2f) : (1.2f + p0 * 5.2f);
        float sym = (eng == 5) ? (p1 - 0.5f) * 0.6f : 0.18f;
        p4_wavefolder_set(&s_folder, drv, sym, 0.75f);
        p4_wavefolder_process_block(&s_folder, wet_l, wet_r, nframes);
    }
    if (eng == 7) { /* Organ +1 Oct upper drawbar */
        memcpy(aux_l, dry_buf, nframes * sizeof(float));
        memcpy(aux_r, dry_buf, nframes * sizeof(float));
        p4_pitch_set(&s_pitch_a, 12.0f, 1.0f, 0.0f);
        p4_pitch_process_block(&s_pitch_a, aux_l, aux_r, nframes);
        for (size_t i = 0; i < nframes; i++) {
            wet_l[i] += aux_l[i] * p1 * 0.65f;
            wet_r[i] += aux_r[i] * p1 * 0.65f;
        }
    } else if (eng == 16 || eng == 41 || eng == 43 || eng == 46 || eng == 47) { /* SHIMMER / AMBIENT OCT */
        float smix = (eng == 16 || eng == 43) ? p0 : ((eng == 41) ? p1 : p2);
        float sfb  = (eng == 16) ? (p1 * 0.68f) : 0.36f;
        if (smix > 0.04f) {
            p4_pitch_set(&s_pitch_a, 12.0f, smix * 0.72f, sfb);
            p4_pitch_process_block(&s_pitch_a, wet_l, wet_r, nframes);
        }
    } else if (eng == 17) { /* CRYSTAL FIFTHS */
        memcpy(aux_l, wet_l, nframes * sizeof(float));
        memcpy(aux_r, wet_r, nframes * sizeof(float));
        p4_pitch_set(&s_pitch_a, 7.0f, p0, 0.15f);
        p4_pitch_process_block(&s_pitch_a, wet_l, wet_r, nframes);
        p4_pitch_set(&s_pitch_b, 12.0f, p1, 0.20f);
        p4_pitch_process_block(&s_pitch_b, aux_l, aux_r, nframes);
        for (size_t i = 0; i < nframes; i++) {
            wet_l[i] = 0.6f * wet_l[i] + 0.5f * aux_l[i];
            wet_r[i] = 0.6f * wet_r[i] + 0.5f * aux_r[i];
        }
    } else if (eng == 18 || eng == 54) { /* BARITONE -12 / SUB-ZERO DRONE */
        p4_pitch_set(&s_pitch_a, -12.0f, (eng == 18) ? p0 : 0.65f, 0.0f);
        p4_pitch_process_block(&s_pitch_a, wet_l, wet_r, nframes);
        if (eng == 18) {
            float fc = 180.0f * fast_pow2_base(5.1699250f, p1);
            p4_moog_set(&s_moog_l, fc, p2 * 0.65f, 1.0f + p3 * 1.8f);
            p4_moog_set(&s_moog_r, fc, p2 * 0.65f, 1.0f + p3 * 1.8f);
            for (size_t i = 0; i < nframes; i++) {
                wet_l[i] = p4_moog_process(&s_moog_l, wet_l[i]);
                wet_r[i] = p4_moog_process(&s_moog_r, wet_r[i]);
            }
        } else {
            p4_flanger_set(&s_flanger, 0.18f, 1.2f + p1 * 4.5f, 0.62f, p1 * 0.72f);
            p4_flanger_process_block(&s_flanger, wet_l, wet_r, nframes);
        }
    } else if (eng == 19) { /* MICROPITCH 12S */
        float st = 0.04f + p0 * 0.24f;
        memcpy(aux_l, wet_l, nframes * sizeof(float));
        memcpy(aux_r, wet_r, nframes * sizeof(float));
        p4_pitch_set(&s_pitch_a, +st, 0.65f, 0.0f);
        p4_pitch_set(&s_pitch_b, -st, 0.65f, 0.0f);
        p4_pitch_process_block(&s_pitch_a, wet_l, aux_l, nframes);
        p4_pitch_process_block(&s_pitch_b, aux_r, wet_r, nframes);
    } else if (eng == 20 && p1 > 0.05f) { /* VIOLIN SWELL shimmer */
        p4_pitch_set(&s_pitch_a, 12.0f, p1 * 0.65f, 0.25f);
        p4_pitch_process_block(&s_pitch_a, wet_l, wet_r, nframes);
    } else if (eng == 23 || eng == 38) { /* ARP PITCH STEP & ARCADE CHIP ARP */
        int sc_i = (int)(p1 * 3.99f);
        float semi = k_arp_semi[sc_i][s_step_idx & 3u];
        p4_pitch_set(&s_pitch_a, semi, (eng == 38) ? 0.88f : p3, 0.05f);
        p4_pitch_process_block(&s_pitch_a, wet_l, wet_r, nframes);
    } else if (eng == 15) { /* PHASER SYNTH */
        p4_phaser_set(&s_phaser, 0.15f + p0 * 4.5f, p1, p2 * 0.85f, 0.78f);
        p4_phaser_process_block(&s_phaser, wet_l, wet_r, nframes);
    } else if (eng == 26) { /* JET FLANGER TZ */
        p4_flanger_set(&s_flanger, 0.12f + p0 * 3.5f, 0.6f + p1 * 5.0f, p2 * 0.85f, 0.75f);
        p4_flanger_process_block(&s_flanger, wet_l, wet_r, nframes);
    } else if (eng == 28 || eng == 29 || eng == 32 || eng == 37 || eng == 50 || eng == 53 || eng == 55) {
        float bits = 8.0f;
        uint16_t ds = 2;
        float cmix = 0.78f;
        if (eng == 29)      { bits = 4.5f + (1.0f - p0) * 5.0f; ds = (uint16_t)(1 + (int)(p0 * 8.0f)); }
        else if (eng == 28) { bits = 5.5f + (1.0f - p0) * 8.5f; ds = (uint16_t)(1 + (int)(p1 * 8.0f)); }
        else if (eng == 32) { bits = 5.5f + (1.0f - p2) * 6.5f; ds = (uint16_t)(1 + (int)(p2 * 5.0f)); cmix = 0.25f + p2 * 0.60f; }
        else if (eng == 37) { bits = 6.5f + (1.0f - p0) * 5.5f; ds = (uint16_t)(1 + (int)(p0 * 4.0f)); }
        else if (eng == 50 || eng == 53) { bits = 5.0f + (1.0f - p1) * 7.0f; ds = (uint16_t)(1 + (int)(p1 * 7.0f)); }
        else if (eng == 55) { bits = 4.5f + (1.0f - p2) * 6.5f; ds = (uint16_t)(1 + (int)(p2 * 8.0f)); }
        p4_bitcrusher_set(&s_crusher, bits, ds, cmix);
        p4_bitcrusher_process_block(&s_crusher, wet_l, wet_r, nframes);
    }

    /* Stereo BBD Chorus for lush synth & ambient engines */
    float ch_mix = 0.0f;
    if (eng == 1 || eng == 2 || eng == 16 || eng == 17 || eng == 19 || eng == 20 ||
        eng == 40 || eng == 43 || eng == 44 || eng == 46) ch_mix = p3 * 0.70f;
    else if (eng == 13 || eng == 37 || eng == 41) ch_mix = p2 * 0.75f;
    else if (eng == 31) ch_mix = p1 * 0.55f;
    else if (eng == 0 || eng == 3 || eng == 34 || eng == 42 || eng == 45 || eng == 47) ch_mix = 0.35f;
    if (ch_mix > 0.02f) {
        p4_chorus_set(&s_chorus, 0.45f, 3.2f, ch_mix);
        p4_chorus_process_block(&s_chorus, wet_l, wet_r, nframes);
    }

    /* Smooth Wet-Bus Auto-Makeup Leveler (equalizes quiet bandpass/ambient/formant engines
     * with loud saw/sub engines; only active while gate is open so noise floor never rises) */
    float blk_wet_pk = 0.0f;
    for (size_t i = 0; i < nframes; i++) {
        float aw = fmaxf(fabsf(wet_l[i]), fabsf(wet_r[i]));
        if (aw > blk_wet_pk) blk_wet_pk = aw;
    }
    if (s_gate_gain > 0.25f && blk_wet_pk > 0.015f) {
        s_wet_env += 0.06f * (blk_wet_pk - s_wet_env);
        float want_agc = 0.52f / (s_wet_env + 0.08f);
        if (want_agc < 1.0f) want_agc = 1.0f;
        if (want_agc > 3.4f) want_agc = 3.4f;
        s_wet_agc += 0.08f * (want_agc - s_wet_agc);
    }

    /* Global Dry/Wet Parallel Blend + Pre-FX Soft Rounding + Global Stereo FREEZE Pad */
    const float mix = bypass ? 0.0f : s_sm.mix;
    const float frz_glen = 12000.0f; /* 250 ms smooth stereo Hann grain */
    for (size_t i = 0; i < nframes; i++) {
        if (s_switch_fade < 1.0f) {
            s_switch_fade += 0.0014f;
            if (s_switch_fade > 1.0f) s_switch_fade = 1.0f;
        }
        float d  = soft_ceiling(dry_buf[i] * 1.45f);
        float wl = soft_ceiling(wet_l[i] * s_wet_agc) * s_switch_fade;
        float wr = soft_ceiling(wet_r[i] * s_wet_agc) * s_switch_fade;
        float live_l = (1.0f - mix) * d + mix * wl;
        float live_r = (1.0f - mix) * d + mix * wr;

        /* Continuously capture stereo synth output into internal SRAM ring when not frozen */
        if (s_grain_l && s_grain_r && !freeze && eng != 21) {
            uint32_t wi = s_grain_wr & GRAIN_BUF_MSK;
            s_grain_l[wi] = (int16_t)(clampf(live_l, -1.0f, 1.0f) * 32767.0f);
            s_grain_r[wi] = (int16_t)(clampf(live_r, -1.0f, 1.0f) * 32767.0f);
            s_grain_wr++;
        }

        /* Smooth global FREEZE envelope (click-free fade in/out on all 56 engines!) */
        s_frz_env += (freeze ? 0.0012f : 0.0008f) * ((freeze ? 1.0f : 0.0f) - s_frz_env);
        if (s_frz_env > 0.0005f && s_grain_l && s_grain_r) {
            s_frz_phase += (1.0f / 12000.0f);
            if (s_frz_phase >= 1.0f) s_frz_phase -= 1.0f;
            float pb = s_frz_phase + 0.5f;
            if (pb >= 1.0f) pb -= 1.0f;
            float wa = 0.5f - 0.5f * p4_fast_cos_turns(s_frz_phase);
            float wb = 1.0f - wa;
            uint32_t ia = (s_frz_start + (uint32_t)(s_frz_phase * frz_glen)) & GRAIN_BUF_MSK;
            uint32_t ib = (s_frz_start + (uint32_t)(pb * frz_glen)) & GRAIN_BUF_MSK;
            float fl = ((float)s_grain_l[ia] * wa + (float)s_grain_l[ib] * wb) * (1.0f / 32768.0f);
            float fr = ((float)s_grain_r[ia] * wa + (float)s_grain_r[ib] * wb) * (1.0f / 32768.0f);
            out_l[i] = live_l * (1.0f - 0.25f * s_frz_env) + fl * (1.15f * s_frz_env);
            out_r[i] = live_r * (1.0f - 0.25f * s_frz_env) + fr * (1.15f * s_frz_env);
        } else {
            out_l[i] = live_l;
            out_r[i] = live_r;
        }
    }

    /* ── Always-Available Studio Tape Delay & 4x4 Hadamard FDN Reverb ────── */
    if (!bypass) {
        if (s_sm.dly_mix > 0.01f) {
            float dms = 40.0f + s_sm.dly_time * 1160.0f;
            p4_tape_delay_set(&s_delay, dms, s_sm.dly_fb * 0.85f, s_sm.dly_mix * 0.72f, 0.28f);
            p4_tape_delay_process_block(&s_delay, out_l, out_r, nframes);
        }
        if (s_sm.rev_mix > 0.01f) {
            float dec = 0.22f + s_sm.rev_size * 0.72f;
            float dmp = 0.08f + s_sm.rev_damp * 0.82f;
            p4_fdn_reverb_set(&s_reverb, dec, dmp, s_sm.rev_mix * 0.78f);
            p4_fdn_reverb_process_block(&s_reverb, out_l, out_r, nframes);
        }
    }

    /* Mix 16-voice x 16-step Drum Sequencer cleanly onto master bus before soft limiter */
    strata_drums_render_add(out_l, out_r, nframes);

    /* Studio Output Soft Limiter + Final Transparent Soft-Knee Ceiling + Peak Meters (fused pass) */
    p4_comp_process_block(&s_limiter, out_l, out_r, nframes);
    for (size_t i = 0; i < nframes; i++) {
        float ol = soft_ceiling(out_l[i]);
        float orr = soft_ceiling(out_r[i]);
        out_l[i] = ol;
        out_r[i] = orr;
        float ad = fabsf(dry_buf[i]);
        float aw = fmaxf(fabsf(ol), fabsf(orr));
        if (ad > pk_d) pk_d = ad;
        if (aw > pk_w) pk_w = aw;
    }
    if (pk_d > s_dry_pk) s_dry_pk = pk_d;
    if (pk_w > s_wet_pk) s_wet_pk = pk_w;
}

void gsynth_get_telemetry(gsynth_telemetry_t *out)
{
    if (!out) return;
    out->dry_peak  = s_dry_pk;
    out->wet_peak  = s_wet_pk;
    out->env_level = s_env_fast;
    out->gate_open = s_gate_gain;
    s_dry_pk *= 0.72f;
    s_wet_pk *= 0.72f;
}

bool gsynth_preset_save(uint8_t slot)
{
    if (slot >= 8) return false;
    static p4_patch_doc_t doc;
    char name[32], path[64];
    const gsynth_engine_meta_t *m = gsynth_get_meta(s_engine);
    snprintf(name, sizeof(name), "RIG%u %s", (unsigned)(slot + 1), m->name);
    snprintf(path, sizeof(path), "/sdcard/projects/strata_rig_%u.p4patch", (unsigned)(slot + 1));

    const strata_drums_state_t *ds = strata_drums_state();
    p4_patch_doc_init(&doc, name, "p4-strata");
    doc.bpm   = ds->bpm;
    doc.swing = ds->swing;

    p4_patch_doc_set(&doc, "engine",   (float)s_engine);
    p4_patch_doc_set(&doc, "p0",       s_params.p[0]);
    p4_patch_doc_set(&doc, "p1",       s_params.p[1]);
    p4_patch_doc_set(&doc, "p2",       s_params.p[2]);
    p4_patch_doc_set(&doc, "p3",       s_params.p[3]);
    p4_patch_doc_set(&doc, "in_gain",  s_params.in_gain);
    p4_patch_doc_set(&doc, "gate",     s_params.gate);
    p4_patch_doc_set(&doc, "mix",      s_params.mix);
    p4_patch_doc_set(&doc, "dly_time", s_params.dly_time);
    p4_patch_doc_set(&doc, "dly_fb",   s_params.dly_fb);
    p4_patch_doc_set(&doc, "dly_mix",  s_params.dly_mix);
    p4_patch_doc_set(&doc, "rev_size", s_params.rev_size);
    p4_patch_doc_set(&doc, "rev_damp", s_params.rev_damp);
    p4_patch_doc_set(&doc, "rev_mix",  s_params.rev_mix);
    p4_patch_doc_set(&doc, "drum_kit", (float)ds->kit);
    p4_patch_doc_set(&doc, "drum_vol", ds->volume);

    return (p4_patch_save_file(&doc, path) == ESP_OK);
}

bool gsynth_preset_load(uint8_t slot)
{
    if (slot >= 8) return false;
    static p4_patch_doc_t doc;
    char path[64];
    snprintf(path, sizeof(path), "/sdcard/projects/strata_rig_%u.p4patch", (unsigned)(slot + 1));
    if (p4_patch_load_file(path, &doc) != ESP_OK) {
        return false;
    }

    int eng = (int)(p4_patch_doc_get(&doc, "engine", 0.0f) + 0.5f);
    if (eng < 0 || eng >= GSYNTH_NUM_ENGINES) eng = 0;
    gsynth_select_engine((uint8_t)eng);

    s_params.p[0]     = clampf(p4_patch_doc_get(&doc, "p0",       s_params.p[0]), 0.0f, 1.0f);
    s_params.p[1]     = clampf(p4_patch_doc_get(&doc, "p1",       s_params.p[1]), 0.0f, 1.0f);
    s_params.p[2]     = clampf(p4_patch_doc_get(&doc, "p2",       s_params.p[2]), 0.0f, 1.0f);
    s_params.p[3]     = clampf(p4_patch_doc_get(&doc, "p3",       s_params.p[3]), 0.0f, 1.0f);
    s_params.in_gain  = clampf(p4_patch_doc_get(&doc, "in_gain",  s_params.in_gain), 0.0f, 1.0f);
    s_params.gate     = clampf(p4_patch_doc_get(&doc, "gate",     s_params.gate), 0.0f, 1.0f);
    s_params.mix      = clampf(p4_patch_doc_get(&doc, "mix",      s_params.mix), 0.0f, 1.0f);
    s_params.dly_time = clampf(p4_patch_doc_get(&doc, "dly_time", s_params.dly_time), 0.0f, 1.0f);
    s_params.dly_fb   = clampf(p4_patch_doc_get(&doc, "dly_fb",   s_params.dly_fb), 0.0f, 1.0f);
    s_params.dly_mix  = clampf(p4_patch_doc_get(&doc, "dly_mix",  s_params.dly_mix), 0.0f, 1.0f);
    s_params.rev_size = clampf(p4_patch_doc_get(&doc, "rev_size", s_params.rev_size), 0.0f, 1.0f);
    s_params.rev_damp = clampf(p4_patch_doc_get(&doc, "rev_damp", s_params.rev_damp), 0.0f, 1.0f);
    s_params.rev_mix  = clampf(p4_patch_doc_get(&doc, "rev_mix",  s_params.rev_mix), 0.0f, 1.0f);

    strata_drums_state_t *ds = strata_drums_state();
    if (doc.bpm >= 60.0f && doc.bpm <= 180.0f) ds->bpm = doc.bpm;
    if (doc.swing >= 0.0f && doc.swing <= 0.45f) ds->swing = doc.swing;
    int kit = (int)(p4_patch_doc_get(&doc, "drum_kit", (float)ds->kit) + 0.5f);
    if (kit >= 0 && kit < STRATA_DRUM_KITS) strata_drums_select_kit((uint8_t)kit, false);
    ds->volume = clampf(p4_patch_doc_get(&doc, "drum_vol", ds->volume), 0.0f, 1.0f);
    return true;
}
