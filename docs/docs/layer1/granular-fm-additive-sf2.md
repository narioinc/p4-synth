---
title: Granular, 6-Op FM, Additive & SoundFont
sidebar_position: 8
---

# Granular, 6-Op FM, Additive & SoundFont (`.sf2`)

These four Layer 1 DSP engines exploit the ESP32-P4's **32 MB PSRAM**, **IRAM fast sine LUT (`p4_fastmath.h`)**, and dual-core HP CPU to provide studio-grade synthesis and multisampling with zero heap allocation inside the Core 1 audio callback.

---

## 1. Granular Cloud & Live Freeze (`p4_granular.h`)

A PSRAM-backed circular capture buffer with up to `P4_GRANULAR_MAX_GRAINS` (`16`) overlapping windowed grains.

### `esp_err_t p4_granular_init(p4_granular_t *g, float sample_rate, float max_seconds)`
- **`g`**: Engine state struct.
- **`sample_rate`**: Audio sample rate in Hz (e.g., `48000.0f`); converts `grain_ms` and `density_hz` into exact per-sample phase strides.
- **`max_seconds`**: Circular buffer duration in seconds (stored as mono `int16_t` in PSRAM, `96 KB/s` at 48 kHz; falls back to internal SRAM if PSRAM is absent).

### `void p4_granular_set_params(p4_granular_t *g, const p4_granular_params_t *params)`
Clamps every DSP parameter to safe bounds to prevent NaN or runaway feedback:
- **`position` (`[0.0 .. 1.0]`)**: Normalized delay behind the live writehead (`0.0` = newest audio, `1.0` = oldest audio).
- **`grain_ms` (`[5.0 .. 500.0]`)**: Grain envelope length `L = (grain_ms / 1000) * fs`. Shorter grains create pitched metallic textures; longer grains preserve acoustic transients.
- **`density_hz` (`[0.5 .. 80.0]`)**: Grain spawn rate `lambda` in grains/sec; phase accumulator increments by `lambda / fs` per sample.
- **`pitch_semitones` (`[-24 .. +24]`) & `pitch_jitter` (`[0 .. 12]`)**: Playback stride `r = 2^((semitones + jitter_rand) / 12)`.
- **`spray` (`[0.0 .. 1.0]`)**: Uniform random scatter around `position` to decorrelate overlapping grains and eliminate comb-filtering.
- **`stereo_spread` (`[0.0 .. 1.0]`)**: Equal-power pan spread `pan_L = sin((pi/2)*(1-p))`, `pan_R = sin((pi/2)*p)` per spawned grain.
- **`reverse_prob` (`[0.0 .. 1.0]`)**: Probability that a grain's read stride is negated (`r = -r`).
- **`feedback` (`[0.0 .. 0.85]`)**: Wet mono cloud fed back into the circular capture buffer through `p4_fast_tanhf()` soft saturation (capped at `0.85` for guaranteed BIBO stability).
- **`window`**: `P4_GRAIN_WIN_HANN` (smooth sidelobes), `P4_GRAIN_WIN_TUKEY` (flat top preserves transients), `P4_GRAIN_WIN_TRIANGLE` (minimal CPU), or `P4_GRAIN_WIN_EXP_DECAY` (percussive clouds).
- **`freeze`**: Halts circular buffer writes so the current audio cloud sustains indefinitely.

### `void p4_granular_process(p4_granular_t *g, const float *in_l, const float *in_r, float *out_l, float *out_r, uint32_t frames)`
- **`in_l`, `in_r`**: Dry stereo input blocks (may be `NULL` when playing a frozen sample loaded via `p4_granular_load_pcm()`).
- **`out_l`, `out_r`**: Output stereo blocks (`frames` samples).

---

## 2. 6-Operator DX-Style FM / PM Engine (`p4_fm_ops.h`)

Implements a 6-operator phase-modulation voice with all **32 classic DX7 routing algorithms**, an optional custom `6 × 6` modulation matrix, 4-stage DX rate/level envelopes, velocity/key scaling, and 2-sample averaged self-feedback to suppress Nyquist limit-cycle oscillation.

### `void p4_fm_voice_init(p4_fm_voice_t *v, float sample_rate)`
Initializes voice state and loads preset `0` (Classic DX E-Piano).

### `void p4_fm_patch_preset(p4_fm_patch_t *patch, uint8_t preset_idx)`
Populates 6 built-in classic FM patches: `0` E-Piano (Alg 5), `1` Solid FM Bass (Alg 16), `2` Tubular Bell (Alg 5, `3.5×` inharmonic ratios), `3` Poly Brass (Alg 22), `4` Drawbar Organ (Alg 32), `5` Crystal Shimmer Pad (Alg 19).

### `void p4_fm_voice_note_on(p4_fm_voice_t *v, uint8_t midi_note, float velocity)`
- **`midi_note` (`[0..127]`)**: Computes fundamental `f0 = 440 * 2^((n - 69) / 12)` and operator phase increments `inc = (f_i * 2^32) / fs` (clamped below `0.48 * fs`).
- **`velocity` (`[0..1]`)**: Combined with each operator's `vel_sens` and `key_scale` into `vel_gain`. Resets operator phases to `0` for consistent percussive attacks.

### `void p4_fm_voice_render_add(p4_fm_voice_t *v, float *out, uint32_t frames)`
Evaluates operators `5 -> 0` in-sample so modulators feed carriers with zero extra sample delay, summing carriers normalized by `0.45 / sqrt(N_carriers)` into `out`. Automatically deactivates the voice when all carrier envelopes reach `P4_FM_ENV_OFF`.

---

## 3. 32-Partial Additive & Formant Engine (`p4_additive.h`)

Synthesizes up to `32` phase-coherent sine partials with automatic Nyquist rolloff (zero aliasing), stiff-string/bell inharmonicity stretch, harmonic comb sculpting, and 3-formant vocal shaping.

### `void p4_additive_set_params(p4_additive_t *a, const p4_additive_params_t *params)`
- **`num_partials` (`[1..32]`)**: Active harmonic count.
- **`tilt` (`[-1..+1]`)**: Spectral slope exponent `alpha = 1 - 0.85 * tilt`, weighting partial `n` by `n^(-alpha)`.
- **`odd_even` (`[-1..+1]`)**: Attenuates even harmonics (`< 0`, square-like) or upper odd harmonics (`> 0`).
- **`inharmonicity` (`[0..0.08]`)**: Stiff-string dispersion `f_n = n * f0 * sqrt(1 + B * n^2)`, morphing harmonic spectra into piano/bell/marimba overtones.
- **`comb_depth`, `comb_freq`**: Sinusoidal spectral comb notches across partial indices.
- **`vowel`, `formant_mix`, `formant_shift`**: Evaluates a 3-Gaussian vocal formant envelope (`/a/`, `/e/`, `/i/`, `/o/`, `/u/`) directly at each partial's exact frequency `f_n` (zero extra per-sample filter CPU!).
- All active partial gains are RMS-normalized (`sum(w_n^2) = const`) and smoothly rolled off in the top 8% below Nyquist.

### `void p4_additive_set_custom_partials(p4_additive_t *a, const float *weights, uint8_t count)`
Overrides parametric spectral shaping with user-supplied per-partial weights (e.g., from a touch harmonic bar graph); pass `NULL` to return to parametric mode.

---

## 4. SoundFont 2 (`.sf2`) Multisample Player (`p4_sf2.h`)

Parses standard RIFF/`sfbk` SoundFont 2 files from SD card directly into ESP32-P4 PSRAM and renders up to `16` polyphonic voices with 4-point cubic Hermite interpolation and seamless loop sustain.

### `esp_err_t p4_sf2_load_file(p4_sf2_player_t *sf, const char *path, size_t max_pool_bytes)`
- **`path`**: VFS path (e.g. `"/sdcard/sf2/grand_piano.sf2"`).
- **`max_pool_bytes`**: Hard PSRAM cap so oversized SoundFonts never exhaust system memory.
- Parses `sdta/smpl` (`int16_t` PCM pool) and `pdta/shdr` (sample start/end, loop points, `sample_rate`, `orig_pitch`, `pitch_corr`), sorting and partitioning key ranges cleanly across distinct root keys.

### `void p4_sf2_render_add(p4_sf2_player_t *sf, float *out_l, float *out_r, uint32_t frames)`
Evaluates each active voice's fractional PSRAM index using a 4-point Catmull-Rom/Hermite polynomial to suppress resampling aliasing, wrapping seamlessly across `[loop_start .. loop_end]` while sustained.

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_granular_init()` / `load_pcm()` | Core 0 only (**PSRAM**) | Allocates `96 KB/s` (`int16_t` @ 48 kHz) in PSRAM (`10 s` = `960 KB`). Never call from Core 1. | Choose `max_seconds` between `2.0` and `6.0 s` (`192–576 KB`) for live cloud FX; always check `ESP_OK` return. |
| `p4_granular_set_params()` & `p4_granular_process()` | Core 1 `render_cb` | CPU scales directly with active overlapping grains (`density_hz * grain_ms / 1000`, capped at `16`). `16` simultaneous grains with `HANN` window + PSRAM reads ≈ `12–16%` Core 1. | Use `P4_GRAIN_WIN_TRIANGLE` when running alongside other heavy engines; bypass `p4_granular_process()` when `mix <= 0.001f` and not recording into the live buffer. |
| `p4_fm_voice_init()` / `patch_preset()` / `note_on()` / `render_add()` | Core 1 (`< 320 B` SRAM per voice) | `6` operators × `8` voices = `48` simultaneous IRAM sine-LUT operators (`~15–20%` Core 1 @ 48 kHz). `p4_fm_voice_note_on()` computes `powf()` once per note. | Disable unused operators (`level == 0`) in custom patches; cap FM polyphony at `6–8` voices when sharing Core 1 with reverb + delay + other tracks. |
| `p4_additive_set_params()` / `set_custom_partials()` / render | Core 1 (`< 512 B` SRAM per voice) | `p4_additive_set_params()` runs `32× (powf + 3× expf)` for tilt & formants — **expensive if called every block!** Per-sample cost scales linearly with `num_partials` (`32` partials × `6` voices = `192` sines ≈ `25%` Core 1). | Call `p4_additive_set_params()` **only when a knob/vowel changes** (never per sample); use `12–16` partials for polyphonic pads and reserve `32` partials for mono/duophonic leads. |
| `p4_sf2_load_file()` | Core 0 only (**PSRAM**) | Blocking SD read + PSRAM allocation up to `max_pool_bytes`. An uncapped GM SoundFont (`> 24 MB`) will starve the DSI framebuffer (`1.8 MB`) and OTA/Wi-Fi buffers. | Always pass a strict `max_pool_bytes` (e.g. `8 * 1024 * 1024` = `8 MB`) and silence active SF2 voices before loading a new `.sf2` file. |
| `p4_sf2_render_add()` | Core 1 `render_cb` | `16` simultaneous voices reading 4-point Hermite PSRAM windows can hit PSRAM bandwidth limits if a `1280×720` DSI display is refreshing simultaneously. | Keep active SF2 polyphony `<= 10–12` voices when the 7" DSI display is attached, and use quick voice-stealing on quiet release tails. |
