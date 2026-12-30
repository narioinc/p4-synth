---
title: Granular, 6-Op FM, Additive & SoundFont
sidebar_position: 8
---

# Granular, 6-Op FM, Additive & SoundFont (`.sf2`)

Four flagship synthesis and multisampling engines in **Layer 1 (`sdk/layer1`)** that leverage the ESP32-P4's **32 MB PSRAM** and **IRAM fast sine LUT (`p4_fastmath.h`)** with zero heap allocations inside Core 1's `render_cb`:

| Header | Core / Memory | Responsibility |
| :--- | :--- | :--- |
| [`p4_granular.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_granular.h) | Init/Load Core 0 • Process Core 1 (`96 KB/s` PSRAM) | Live circular PSRAM granular cloud & freeze engine (`16` overlapping windowed stereo grains) |
| [`p4_fm_ops.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_fm_ops.h) | Core 1 (`< 320 B` SRAM/voice) | 6-operator DX7-style FM/PM voice with all 32 classic algorithms, custom 6×6 matrix, 4-stage DX envelopes, & 2-sample feedback |
| [`p4_additive.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_additive.h) | Core 1 (`< 512 B` SRAM/voice) | 32-partial phase-coherent additive synthesizer with Nyquist rolloff, inharmonicity, comb sculpting, & 3-band vocal formants |
| [`p4_sf2.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sf2.h) | Load Core 0 • Render Core 1 (PSRAM pool) | Standard RIFF/`sfbk` SoundFont 2 (`.sf2`) multisample player (`128` zones, `16` voices, 4-point Hermite, sustain loops) |

---

## 1. Granular Cloud & Live Freeze (`p4_granular.h`)

### Constants, Enum & Structs
```c
#define P4_GRANULAR_MAX_GRAINS 16

typedef enum {
    P4_GRAIN_WIN_HANN = 0,   /* 0.5*(1 - cos(2*pi*u)), smooth spectral sidelobes */
    P4_GRAIN_WIN_TUKEY,      /* Flat-top alpha=0.5: preserves transient energy */
    P4_GRAIN_WIN_TRIANGLE,   /* Bartlett triangle: lowest CPU, constant-sum @ 50% overlap */
    P4_GRAIN_WIN_EXP_DECAY,  /* Fast-attack exponential-decay percussive clouds */
} p4_grain_window_t;

typedef struct {
    float             position;        /* Normalized readhead [0.0=newest .. 1.0=oldest] */
    float             grain_ms;        /* Grain duration in ms [5.0 .. 500.0] */
    float             density_hz;      /* Grain spawn rate in grains/sec [1.0 .. 80.0] */
    float             pitch_semitones; /* Transposition [-24.0 .. +24.0] */
    float             pitch_jitter;    /* Random per-grain pitch scatter [0.0 .. 12.0 st] */
    float             spray;           /* Random per-grain position scatter [0.0 .. 1.0] */
    float             stereo_spread;   /* Equal-power random stereo pan width [0.0 .. 1.0] */
    float             reverse_prob;    /* Probability a grain plays backwards [0.0 .. 1.0] */
    float             feedback;        /* Wet cloud feedback into buffer [0.0 .. 0.85] (tanh-clamped) */
    float             mix;             /* Dry/wet blend [0.0 .. 1.0] */
    p4_grain_window_t window;          /* Envelope window shape */
    bool              freeze;          /* Halts buffer writes to sustain current cloud indefinitely */
} p4_granular_params_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds)` | Core 0 | Allocates mono `int16_t` circular buffer (`96 KB/s` @ `48 kHz`) in PSRAM (SRAM fallback). Returns `ESP_OK` or `ESP_ERR_NO_MEM`. |
| `void p4_granular_free(p4_granular_t *g)` | Core 0 | Releases PSRAM capture buffer. |
| `void p4_granular_reset(p4_granular_t *g)` | Core 0/1 | Zeroes buffer contents and silences all 16 grains without reallocating memory. |
| `void p4_granular_load_pcm(p4_granular_t *g, const int16_t *pcm, uint32_t num_frames)` | Core 0 | Copies external mono `int16_t` sample (`clamped to g->buf_frames`) into the cloud buffer and enables `freeze = true`. |
| `void p4_granular_set_params(p4_granular_t *g, const p4_granular_params_t *params)` | Core 0/1 | Copies and clamps all parameters to safe BIBO-stable ranges (`feedback <= 0.85f`). |
| `void p4_granular_process(p4_granular_t *g, const float *in_l, const float *in_r, float *out_l, float *out_r, uint32_t frames)` | Core 1 | Records `(in_l + in_r)*0.5 + fb` when `!freeze` (`in_l`/`in_r` may be `NULL` for pure frozen playback) and renders up to 16 active grains into `out_l`/`out_r`. |

---

## 2. 6-Operator DX-Style FM / PM Engine (`p4_fm_ops.h`)

### Constants, Enums & Structs
```c
#define P4_FM_NUM_OPS        6
#define P4_FM_NUM_ALGORITHMS 32

typedef struct {
    float ratio;          /* Frequency ratio relative to note pitch (e.g., 1.0, 2.0, 3.5) */
    float detune_hz;      /* Fine additive offset in Hz [-10.0 .. +10.0] */
    float fixed_hz;       /* If > 0.0f, ignores note pitch and oscillates at fixed_hz */
    float output_level;   /* Amplitude / modulation index [0.0 .. 1.0] */
    float vel_sens;       /* Velocity sensitivity [0.0 .. 1.0] */
    float key_scale;      /* Keyboard level scaling [-1.0 .. +1.0] */
    float rates[4];       /* 4-stage DX segment durations in seconds [0.001 .. 10.0] */
    float levels[4];      /* Segment targets [0.0 .. 1.0] (levels[2]=sustain, levels[3]=0) */
} p4_fm_op_param_t;

typedef struct {
    uint8_t          algorithm;       /* [0 .. 31] (DX7 Alg 1..32) */
    float            feedback;        /* 2-sample averaged self-feedback [0.0 .. 1.0] */
    float            mod_wheel;       /* Global modulator scaling [0.0 .. 1.0] */
    bool             use_custom_mat;  /* true = use custom_mod[dst][src] instead of algorithm */
    float            custom_mod[6][6];/* Custom phase-modulation depth matrix */
    uint8_t          custom_carriers; /* Bitmask of carriers (bit 0 = Op1 .. bit 5 = Op6) */
    p4_fm_op_param_t op[6];
} p4_fm_patch_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_fm_voice_init(p4_fm_voice_t *v, float sample_rate)` | Core 0 | Initializes voice state and loads Preset `0` (Classic DX E-Piano). |
| `void p4_fm_patch_preset(p4_fm_patch_t *patch, uint8_t preset_idx)` | Core 0/1 | Populates 6 built-in patches: `0` E-Piano (Alg 5), `1` Solid FM Bass (Alg 16), `2` Tubular Bell (Alg 5, `3.5×` ratio), `3` Poly Brass (Alg 22), `4` Drawbar Organ (Alg 32), `5` Crystal Shimmer Pad (Alg 19). |
| `void p4_fm_voice_set_patch(p4_fm_voice_t *v, const p4_fm_patch_t *patch)` | Core 0/1 | Applies `patch` to an active or idle voice smoothly. |
| `void p4_fm_voice_note_on(p4_fm_voice_t *v, uint8_t midi_note, float velocity)` | Core 1 | Computes `f0 = 440 * 2^((midi_note - 69) / 12)`, clamps operator frequencies below `0.48 * fs`, applies `vel_sens`/`key_scale`, resets phases to `0`, and starts all 6 envelopes. |
| `void p4_fm_voice_note_off(p4_fm_voice_t *v)` | Core 1 | Transitions all 6 operator envelopes into `P4_FM_ENV_RELEASE`. |
| `void p4_fm_voice_render_add(p4_fm_voice_t *v, float *out, uint32_t frames)` | Core 1 | Evaluates operators `5 → 0` via `p4_fast_sin_ph32()`, **adding** carrier sum (`0.45 / sqrt(N_carriers)`) into mono `out`. Auto-deactivates when all carriers finish release. |

---

## 3. 32-Partial Additive & Formant Engine (`p4_additive.h`)

### Enum & Struct
```c
#define P4_ADDITIVE_MAX_PARTIALS 32

typedef enum {
    P4_VOWEL_NONE = 0,
    P4_VOWEL_A, /* F1=730 Hz, F2=1090 Hz, F3=2440 Hz */
    P4_VOWEL_E, /* F1=530 Hz, F2=1840 Hz, F3=2480 Hz */
    P4_VOWEL_I, /* F1=270 Hz, F2=2290 Hz, F3=3010 Hz */
    P4_VOWEL_O, /* F1=570 Hz, F2=840 Hz,  F3=2410 Hz */
    P4_VOWEL_U, /* F1=300 Hz, F2=870 Hz,  F3=2240 Hz */
} p4_vowel_t;

typedef struct {
    uint8_t    num_partials;  /* Active harmonic count [1 .. 32] */
    float      tilt;          /* Spectral slope [-1.0=dark 1/n^2 .. 0.0=saw .. +1.0=bright] */
    float      odd_even;      /* Parity balance [-1.0=odd/square .. 0.0=all .. +1.0=even] */
    float      inharmonicity; /* Stiff-string/bell stretch B [0.0 .. 0.08]: f_n = n*f0*sqrt(1+B*n^2) */
    float      comb_depth;    /* Spectral comb notch depth [0.0 .. 1.0] */
    float      comb_freq;     /* Spectral comb periodicity [0.5 .. 8.0] */
    float      formant_mix;   /* 3-Gaussian vocal formant blend [0.0 .. 1.0] */
    float      formant_shift; /* Formant frequency multiplier [0.5 .. 2.0] */
    p4_vowel_t vowel;         /* Active vowel profile */
} p4_additive_params_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_additive_init(p4_additive_t *a, float sample_rate)` | Core 0 | Initializes default saw-like 32-partial harmonic spectrum. |
| `void p4_additive_set_params(p4_additive_t *a, const p4_additive_params_t *params)` | Core 0/1 (on change) | Recomputes RMS-normalized partial amplitudes (`tilt`, `odd_even`, `comb`, 3-Gaussian `vowel` formants) and Nyquist-bandlimited increments. Call only on parameter change. |
| `void p4_additive_set_freq(p4_additive_t *a, float freq_hz)` | Core 1 | Updates fundamental `freq_hz` and smoothly rolls off partials approaching Nyquist (`0.92..1.0 × fs/2`). |
| `void p4_additive_set_custom_partials(p4_additive_t *a, const float *weights, uint8_t count)` | Core 0/1 | Overrides parametric shaping with `weights[0..count-1]` (`[0..1]`, e.g., touch harmonic bars); pass `NULL` to return to parametric mode. |
| `void p4_additive_reset_phase(p4_additive_t *a)` | Core 1 | Resets all 32 partial phases to `0` for punchy phase-locked attacks. |
| `void p4_additive_render(p4_additive_t *a, float *out, uint32_t frames)` | Core 1 | **Overwrites** `out[0..frames-1]` with the summed phase-coherent sine bank. |

---

## 4. SoundFont 2 (`.sf2`) Multisample Player (`p4_sf2.h`)

### Constants & Key Struct
```c
#define P4_SF2_MAX_ZONES   128
#define P4_SF2_MAX_VOICES  16

typedef struct {
    char     name[24];
    uint32_t start, end;           /* Sample bounds in PSRAM pool (frames) */
    uint32_t loop_start, loop_end; /* Sustain loop points (frames) */
    uint32_t sample_rate;          /* Native recorded sample rate (Hz) */
    uint8_t  root_key;             /* Original MIDI pitch [0 .. 127] */
    int8_t   pitch_corr;           /* Fine tuning correction in cents [-50 .. +50] */
    uint8_t  key_lo, key_hi;       /* Keyboard trigger range [0 .. 127] */
    uint8_t  vel_lo, vel_hi;       /* Velocity layer range [0 .. 127] */
    bool     loop_enable;          /* Sustain via loop_start..loop_end */
    float    gain;                 /* Linear zone gain trim */
} p4_sf2_zone_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_sf2_init(p4_sf2_player_t *sf, float sample_rate)` / `p4_sf2_free(sf)` | Core 0 | Initializes player (default attack/release) / frees PSRAM `smpl_pool`. |
| `esp_err_t p4_sf2_load_file(p4_sf2_player_t *sf, const char *path, size_t max_pool_bytes)` | Core 0 | Parses RIFF `sfbk` (`sdta/smpl` + `pdta/shdr`) from microSD into PSRAM, capping memory at `max_pool_bytes` (e.g., `8 * 1024 * 1024`), and partitions key ranges automatically. |
| `esp_err_t p4_sf2_add_zone(p4_sf2_player_t *sf, const p4_sf2_zone_t *zone)` | Core 0 | Manually registers a custom key/velocity zone pointing into `smpl_pool`. |
| `void p4_sf2_note_on(p4_sf2_player_t *sf, uint8_t midi_note, uint8_t velocity)` | Core 1 | Triggers all matching key/velocity zones (`velocity` `1..127`), stealing the oldest voice if all 16 are active. |
| `void p4_sf2_note_off(p4_sf2_player_t *sf, uint8_t midi_note)` / `p4_sf2_all_notes_off(sf)` | Core 1 | Releases active voices matching `midi_note` / immediately silences all 16 voices. |
| `void p4_sf2_render_add(p4_sf2_player_t *sf, float *out_l, float *out_r, uint32_t frames)` | Core 1 | Renders all active voices with 4-point Catmull-Rom Hermite PSRAM interpolation and seamless sustain loops, **adding** into `out_l`/`out_r`. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_granular_init/load_pcm` vs `process` | Init Core 0 (**PSRAM `96 KB/s`**); Process Core 1 | `16` overlapping `HANN` grains reading PSRAM ≈ `12–16%` Core 1. | Keep `max_seconds` `2–6 s`; use `P4_GRAIN_WIN_TRIANGLE` alongside heavy engines; bypass when `mix <= 0.001f && freeze`. |
| `p4_fm_voice_*` | Core 1 (`< 320 B`/voice) | `8` voices × `6` ops = `48` IRAM sine ops (`~15–20%` Core 1). | Set `output_level = 0` on unused operators; cap polyphony at `6–8` voices when sharing Core 1 with reverb + delay. |
| `p4_additive_*` | Core 1 (`< 512 B`/voice) | `p4_additive_set_params()` runs `32× (powf + 3× expf)` — never call per sample! `32` partials × `6` voices ≈ `25%` Core 1. | Call `set_params()` only on knob/vowel change; use `12–16` partials for poly pads, `32` for mono/duo leads. |
| `p4_sf2_load_file` vs `render_add` | Load Core 0 (**PSRAM**); Render Core 1 | Uncapped GM SoundFonts (`> 24 MB`) starve the DSI framebuffer; `16` Hermite PSRAM voices compete with 7" DSI DMA. | Cap `max_pool_bytes` at `<= 8–12 MB`, silence voices before loading, and keep active polyphony `<= 10–12` voices with 7" DSI attached. |
