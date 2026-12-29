#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @file p4_wavetable.h
 * @brief Advanced Wavetable Synthesis, Parametric Wave Sections, Hand-Drawn Guardrails,
 *        Real-FFT 8-Octave Mipmaps, 10 Warp Modes, 7x Stereo Unison & Live-Edit Crossfading.
 *
 * Designed for ESP32-P4 (400 MHz Dual-Core RISC-V + PIE SIMD + 32 MB PSRAM) with
 * 100% backwards compatibility for v1 p4_wavetable_bank_t / p4_wt_osc_t callers.
 *
 * Key architecture guarantees:
 *  - Guard-sample 64-byte aligned frame stride (2064 floats = 2048 + 1 sentinel + pad)
 *  - Zero-libm IRAM_ATTR Core 1 inner loops with Q0.32 branchless phase accumulators
 *  - Block-hoisted mipmap & frame pointers so all 7 unison voices stay in L1 D-Cache
 *  - Double-buffered PSRAM A/B pyramids with atomic edit_gen & 64-sample live crossfade
 */

#define P4_WT_FRAME_LEN       2048  /* Standard 2048-sample single-cycle frame */
#define P4_WT_FRAME_STRIDE    2064  /* 2048 + 1 guard sample + 15 pad = 129 x 64B cache lines */
#define P4_WT_MIP_LEVELS      8     /* 8-octave Nyquist band-limited mipmap pyramid */
#define P4_WT_MAX_FRAMES      256
#define P4_WT_MAX_SECTIONS    16    /* Max piecewise wave sections per editable frame */
#define P4_WT_EDIT_HARMONICS  64    /* Interactive FFT harmonic/phase bar count */
#define P4_WT_MAX_UNISON      7     /* Up to 7 stereo unison lanes per oscillator voice */

/* ============================================================================
 * 1. Warp, Morph, Unison & Sub Enumerations
 * ============================================================================ */

typedef enum {
    P4_WT_WARP_NONE = 0,
    P4_WT_WARP_BEND,        /* Asymmetric phase bend +/- (legacy v1 compatible) */
    P4_WT_WARP_SYNC,        /* Hard-sync harmonic sweep (PolyBLEP anti-aliased) */
    P4_WT_WARP_FOLD,        /* 2x oversampled wavefolder saturation */
    P4_WT_WARP_BEND_PINCH,  /* Symmetric center pinch / expand (+/-) */
    P4_WT_WARP_MIRROR,      /* Center phase mirror (hollow/metallic octave bloom) */
    P4_WT_WARP_SYNC_WIN,    /* Half-sine windowed hard-sync (100% click-free formant) */
    P4_WT_WARP_PWM,         /* Variable duty squash + DC-balanced zero hold */
    P4_WT_WARP_FLIP,        /* Polarity inversion at movable phase threshold */
    P4_WT_WARP_FM_PM,       /* Through-zero audio-rate Phase Modulation from fm_in */
    P4_WT_WARP_QUANTIZE,    /* Smooth-mixed stepped amplitude quantizer */
    P4_WT_WARP_COUNT
} p4_wt_warp_mode_t;

typedef enum {
    P4_WT_MORPH_LINEAR = 0, /* Trilinear (sample x frame x fractional mip octave) */
    P4_WT_MORPH_CUBIC,      /* 4-frame Catmull-Rom smooth morph */
    P4_WT_MORPH_STEP,       /* Discrete quantized frame switching (PPG-style) */
} p4_wt_morph_mode_t;

typedef enum {
    P4_WT_DETUNE_LINEAR = 0,
    P4_WT_DETUNE_SUPER,     /* Supersaw-style center-weighted non-linear detune */
    P4_WT_DETUNE_EXP,       /* Wide exponential detune spread */
} p4_wt_detune_curve_t;

typedef enum {
    P4_WT_SUB_OFF = 0,
    P4_WT_SUB_SINE,
    P4_WT_SUB_TRI,
    P4_WT_SUB_SAW,
    P4_WT_SUB_PULSE,
} p4_wt_sub_shape_t;

/* ============================================================================
 * 2. Parametric Wave Sections & 6-Stage Musical Guardrails (Core 0 Authoring)
 * ============================================================================ */

typedef enum {
    P4_WT_SEC_TENSION = 0,     /* Rational concave/linear/convex curve (tension -1..+1) */
    P4_WT_SEC_SMOOTHSTEP,      /* C1 cubic (tension<=0) or C2 quintic (tension>0) S-curve */
    P4_WT_SEC_COSINE,          /* Skewed half-cosine bridge */
    P4_WT_SEC_SINE_LOBE,       /* Linear bridge + windowed resonant sine packet (1..8 lobes) */
    P4_WT_SEC_PULSE_STEP,      /* Variable-duty micro-slewed step plateau */
    P4_WT_SEC_TRI_PEAK,        /* Skewed triangular/parabolic peak */
    P4_WT_SEC_MONOTONE_CUBIC,  /* Fritsch-Carlson monotone cubic Hermite spline (no overshoot) */
    P4_WT_SEC_COUNT
} p4_wt_sec_type_t;

typedef struct {
    float            x_end;    /* Normalized section end phase in (0.0 .. 1.0]; last == 1.0 */
    float            y_start;  /* Start amplitude [-1.0 .. +1.0] */
    float            y_end;    /* End amplitude   [-1.0 .. +1.0] */
    float            tension;  /* Curve bend / skew / lobe intensity [-1.0 .. +1.0] */
    uint8_t          lobes;    /* Half-cycle count (1..8) for P4_WT_SEC_SINE_LOBE */
    p4_wt_sec_type_t type;
} p4_wt_section_t;

typedef struct {
    p4_wt_section_t sections[P4_WT_MAX_SECTIONS];
    uint8_t         num_sections;
} p4_wt_section_list_t;

typedef enum {
    P4_WT_SEAM_NONE = 0,
    P4_WT_SEAM_ZERO_LOCK,      /* Raised-cosine taper pinning y(0)=y(2048)=0 (click-free) */
    P4_WT_SEAM_CYCLIC_BRIDGE,  /* Periodic Hermite bridge matching y(0)=y(2047) & slope */
} p4_wt_seam_mode_t;

typedef enum {
    P4_WT_SYMMETRY_NONE = 0,
    P4_WT_SYMMETRY_MIRROR,     /* Even symmetry: second half mirrors first half */
    P4_WT_SYMMETRY_INVERT,     /* Odd symmetry: second half inverted mirror (pure odd/half-wave) */
} p4_wt_symmetry_t;

typedef enum {
    P4_WT_NORM_NONE = 0,
    P4_WT_NORM_PEAK,           /* Scale peak amplitude to 0.94 */
    P4_WT_NORM_RMS,            /* Constant-loudness RMS=0.48 with 0.95 soft peak ceiling */
} p4_wt_norm_mode_t;

typedef enum {
    P4_WT_GUARD_SILKY = 0,     /* Zero-lock seam, SG smooth, anti-Gibbs, phase lock, RMS norm */
    P4_WT_GUARD_CRISP,         /* Cyclic bridge seam, micro-slew, DC=0, RMS norm */
    P4_WT_GUARD_RAW_CHIP,      /* Tight seam, grid-friendly, DC=0, Peak norm, mip anti-alias */
    P4_WT_GUARD_CUSTOM,
} p4_wt_guard_preset_t;

typedef struct {
    p4_wt_seam_mode_t seam_mode;
    uint16_t          seam_samples;   /* 8..128 samples eased across cyclic boundary */
    uint16_t          slew_samples;   /* 0..24 samples micro-ease for steep vertical cliffs */
    uint8_t           sg_passes;      /* 0..3 passes of circular 7-tap Savitzky-Golay filter */
    uint8_t           snap_x_div;     /* 0=off, or 8/16/32 horizontal grid divisions */
    uint8_t           snap_y_div;     /* 0=off, or 8/16 vertical quantization levels */
    p4_wt_symmetry_t  symmetry;
    bool              remove_dc;      /* Enforce exact zero mean */
    bool              phase_align;    /* Rotate harmonics so fundamental H1 starts at phase 0 */
    bool              anti_gibbs;     /* 12% raised-cosine spectral shoulder in FFT mip baker */
    p4_wt_norm_mode_t norm_mode;
} p4_wt_guardrail_cfg_t;

typedef enum {
    P4_WT_PRESET_SINE = 0,
    P4_WT_PRESET_WARM_SAW,
    P4_WT_PRESET_ASYM_PULSE,
    P4_WT_PRESET_SUB_TRI,
    P4_WT_PRESET_SHARKFIN,
    P4_WT_PRESET_FORMANT_PINCH,
    P4_WT_PRESET_REESE_NOTCH,
    P4_WT_PRESET_FM_PLUCK,
    P4_WT_PRESET_FOLDED_ROAR,
    P4_WT_PRESET_NES_PULSE25,
    P4_WT_PRESET_STAIRS_4BIT,
    P4_WT_PRESET_VOCAL_VOWEL,
    P4_WT_PRESET_COUNT
} p4_wt_section_preset_t;

/* ============================================================================
 * 3. Wavetable Bank (v1 Compatible) & Double-Buffered Live-Editable Workspace
 * ============================================================================ */

typedef struct {
    float   *frames;         /* Active mip 0 pointer in PSRAM (v1 compatible) */
    float   *mipmaps;        /* Active mipmap pyramid: num_mips * num_frames * frame_stride */
    uint16_t num_frames;
    uint8_t  num_mips;       /* 1 if raw, P4_WT_MIP_LEVELS when bandlimited */
    bool     owns_mem;
    /* Extended v2 fields (zero-initialized safely by legacy callers) */
    uint16_t frame_stride;   /* P4_WT_FRAME_STRIDE (2064) or P4_WT_FRAME_LEN (2048) */
    float   *mip_slots[2];   /* Double-buffered A/B pyramids for zero-click live editing */
    volatile uint8_t  active_slot;
    volatile uint32_t edit_gen;
    volatile uint8_t  frame_slot[P4_WT_MAX_FRAMES]; /* Per-frame A/B slot (0 B memcpy on live edit!) */
} p4_wavetable_bank_t;

/**
 * @brief Core 0 Authoring & Editing Workspace bound to a double-buffered p4_wavetable_bank_t.
 *        Holds editable raw waveforms, section descriptors, and 64-harmonic arrays in PSRAM.
 */
typedef struct {
    p4_wavetable_bank_t   bank;
    float                *raw_frames;   /* [num_frames * P4_WT_FRAME_LEN] raw user drawings in PSRAM */
    p4_wt_section_list_t *sec_lists;    /* [num_frames] parametric section lists in PSRAM */
    float                 harm_mag[P4_WT_EDIT_HARMONICS];
    float                 harm_phase[P4_WT_EDIT_HARMONICS];
    p4_wt_guardrail_cfg_t guardrails;
    p4_wt_guard_preset_t  guard_preset;
    uint16_t              selected_frame;
    bool                  initialized;
} p4_wt_editable_t;

/* ============================================================================
 * 4. Single-Oscillator (v1 Compatible) & Unison + Sub Voice (v2)
 * ============================================================================ */

typedef struct {
    const p4_wavetable_bank_t *bank;
    float sr;
    float phase;
    float morph;             /* 0.0 .. 1.0 across bank->num_frames */
    float warp;              /* -1.0 .. +1.0 (0..1 compatible with v1) */
    p4_wt_warp_mode_t warp_mode;
} p4_wt_osc_t;

/**
 * @brief Cache-coherent 7x Stereo Unison + Phase-Locked Sub Wavetable Voice (Core 1).
 *        All unison lanes share block-hoisted mip/frame pointers to stay in L1 D-Cache,
 *        and automatically crossfade across 64 samples when bank->edit_gen increments.
 */
typedef struct {
    const p4_wavetable_bank_t *bank;
    float sr;
    float inv_sr;

    /* Core wavetable parameters */
    float              morph;          /* 0.0 .. 1.0 */
    float              warp;           /* -1.0 .. +1.0 */
    p4_wt_warp_mode_t  warp_mode;
    p4_wt_morph_mode_t morph_mode;

    /* Unison parameters */
    uint8_t              unison_voices;  /* 1 .. P4_WT_MAX_UNISON (7) */
    float                detune_cents;   /* 0.0 .. 100.0 cents */
    p4_wt_detune_curve_t detune_curve;
    float                stereo_spread;  /* 0.0 .. 1.0 */
    float                center_blend;   /* 0.0 .. 1.0 (1.0 = equal, 0.2 = center-heavy) */
    float                phase_rand;     /* 0.0 .. 1.0 (0 = laser lock, 1 = full random) */

    /* Phase-locked Sub Oscillator */
    p4_wt_sub_shape_t    sub_shape;
    int8_t               sub_octave;     /* -2, -1, or 0 */
    float                sub_level;      /* 0.0 .. 1.0 */

    /* Internal 16-byte aligned SoA phase state (Q0.32 fixed-point) */
    uint32_t u_ph[8]    __attribute__((aligned(16)));
    uint32_t sub_ph;
    float    u_pan_l[8] __attribute__((aligned(16)));
    float    u_pan_r[8] __attribute__((aligned(16)));
    float    u_ratio[8] __attribute__((aligned(16)));

    /* Zero-click live-edit crossfade tracking */
    uint32_t seen_gen;
    uint8_t  prev_slot;
    uint8_t  xfade_rem;
    bool     unison_dirty;
} p4_wt_voice_t;

/* ============================================================================
 * 5. Public API — v1 Compatible Core Functions
 * ============================================================================ */

bool  p4_wt_bank_init_builtin(p4_wavetable_bank_t *bank);
bool  p4_wt_bank_load_sd(p4_wavetable_bank_t *bank, const char *wav_path);
void  p4_wt_bank_free(p4_wavetable_bank_t *bank);
void  p4_wt_osc_init(p4_wt_osc_t *osc, const p4_wavetable_bank_t *bank, float sample_rate);
float p4_wt_osc_process(p4_wt_osc_t *osc, float freq_hz);

/* ============================================================================
 * 6. Public API — v2 Authoring, Guardrails, FFT Mipmaps, Spectral Morph & WAV I/O
 * ============================================================================ */

/** @brief Return pointer to a specific (mip, frame) inside bank (handles stride safely). */
const float *p4_wt_bank_frame_ptr(const p4_wavetable_bank_t *bank, uint8_t mip, uint16_t frame_idx);

/** @brief Populate a guardrail configuration struct from a named musical preset. */
void p4_wt_guardrails_preset(p4_wt_guardrail_cfg_t *cfg, p4_wt_guard_preset_t preset);

/** @brief Populate a parametric section list from one of 12 built-in musical presets. */
void p4_wt_sections_preset(p4_wt_section_list_t *list, p4_wt_section_preset_t preset);

/** @brief Evaluate 1..16 parametric wave sections into a 2048-sample single-cycle float buffer. */
void p4_wt_eval_sections(const p4_wt_section_list_t *list, float *out_2048);

/**
 * @brief Apply the 6-stage mathematical & musical guardrail pipeline in-place to a 2048-sample frame
 *        (symmetry, grid snap, cyclic C0/C1 seam closure, cliff slew easing, Savitzky-Golay smooth,
 *        DC removal, fundamental phase alignment, and constant-loudness RMS/peak normalization).
 */
void p4_wt_apply_guardrails(float *frame_2048, const p4_wt_guardrail_cfg_t *cfg);

/** @brief Extract H1..H(num_h) harmonic magnitudes (0..1) and phases (-pi..+pi) via 2048-pt Real FFT. */
void p4_wt_frame_to_harmonics(const float *frame_2048, float *mag_out, float *phase_out, uint16_t num_h);

/** @brief Synthesize a 2048-sample waveform from H1..H(num_h) harmonic magnitudes & phases via Real IFFT. */
void p4_wt_harmonics_to_frame(const float *mag, const float *phase, uint16_t num_h, float *out_2048);

/** @brief Bake 8-octave anti-Gibbs Nyquist mipmaps for ALL frames in bank (Core 0). */
bool p4_wt_bank_bake_mipmaps(p4_wavetable_bank_t *bank, bool anti_gibbs, bool phase_align);

/** @brief Save wavetable bank as Serum/Vital-compatible 16-bit 2048-sample-frame .wav with clm chunk. */
bool p4_wt_bank_save_sd_wav(const p4_wavetable_bank_t *bank, const char *wav_path);

/** @brief Initialize a double-buffered live-editable wavetable workspace (Core 0, PSRAM). */
bool p4_wt_editable_init(p4_wt_editable_t *ed, uint16_t num_frames);
void p4_wt_editable_free(p4_wt_editable_t *ed);

/** @brief Apply a built-in section preset to frame_idx and commit click-free to Core 1. */
bool p4_wt_editable_load_preset(p4_wt_editable_t *ed, uint16_t frame_idx, p4_wt_section_preset_t preset);

/** @brief Load a curated 16-frame factory bank (0=Analog Morph, 1=Formant/Vocal, 2=FM/Metallic, 3=Chip/Growl). */
bool p4_wt_editable_load_factory_bank(p4_wt_editable_t *ed, uint8_t bank_idx);

/** @brief Set guardrail preset and re-bake selected frame immediately. */
void p4_wt_editable_set_guard_preset(p4_wt_editable_t *ed, p4_wt_guard_preset_t preset);

/** @brief Commit edited raw_frames[frame_idx] through guardrails -> 8-mip FFT -> atomic A/B swap. */
bool p4_wt_editable_commit_frame(p4_wt_editable_t *ed, uint16_t frame_idx);

/** @brief Evaluate sec_lists[frame_idx] -> raw_frames[frame_idx] -> guardrails -> atomic A/B swap. */
bool p4_wt_editable_commit_sections(p4_wt_editable_t *ed, uint16_t frame_idx);

/** @brief Synthesize harm_mag/harm_phase -> raw_frames[frame_idx] -> guardrails -> atomic A/B swap. */
bool p4_wt_editable_commit_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx);

/** @brief Refresh ed->harm_mag and ed->harm_phase from active baked frame_idx. */
void p4_wt_editable_sync_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx);

/**
 * @brief Populate intermediate frames between f_start and f_end using either
 *        Time-Domain Crossfade (spectral=false) or Spectral Mag + Shortest-Arc Phase Morph (spectral=true).
 */
bool p4_wt_editable_morph_fill(p4_wt_editable_t *ed, uint16_t f_start, uint16_t f_end, bool spectral);

/** @brief Copy raw waveform & section list from src_frame to dst_frame and commit. */
bool p4_wt_editable_copy_frame(p4_wt_editable_t *ed, uint16_t src_frame, uint16_t dst_frame);

/** @brief Human-readable short names for UI badges/selectors. */
const char *p4_wt_warp_name(p4_wt_warp_mode_t mode);
const char *p4_wt_sec_type_name(p4_wt_sec_type_t type);
const char *p4_wt_guard_name(p4_wt_guard_preset_t preset);
const char *p4_wt_preset_name(p4_wt_section_preset_t preset);

/* ============================================================================
 * 7. Public API — v2 Core 1 Unison + Sub Block Synthesizer
 * ============================================================================ */

void p4_wt_voice_init(p4_wt_voice_t *v, const p4_wavetable_bank_t *bank, float sample_rate);
void p4_wt_voice_set_unison(p4_wt_voice_t *v, uint8_t voices, float detune_cents,
                            p4_wt_detune_curve_t curve, float spread, float center_blend);
void p4_wt_voice_note_on(p4_wt_voice_t *v, float freq_hz, uint32_t rng_seed);

/**
 * @brief Render nframes of stereo wavetable + unison + sub audio (IRAM_ATTR, Core 1 safe).
 *        Adds into out_l/out_r if accumulate==true, otherwise overwrites.
 *        Optional fm_in (length nframes) drives P4_WT_WARP_FM_PM through-zero phase mod.
 */
void p4_wt_voice_process_block(p4_wt_voice_t *v, float freq_hz, const float *fm_in,
                               float *out_l, float *out_r, size_t nframes, bool accumulate);

/**
 * @brief Evaluate one cycle of the current morph+warp waveform into out_pts[num_pts] (Core 0 UI preview).
 */
void p4_wt_preview_warped_cycle(const p4_wavetable_bank_t *bank, float morph,
                                p4_wt_warp_mode_t warp_mode, float warp,
                                float *out_pts, int num_pts);

#ifdef __cplusplus
}
#endif
