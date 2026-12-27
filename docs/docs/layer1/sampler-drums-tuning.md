---
sidebar_position: 11
title: Sampler, Drums & Microtonal Tuning
---

# Multi-Zone Sampler, 808/909 Drums & Microtonal Tuning

**Headers**: [`p4_sampler.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sampler.h) • [`p4_drums.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_drums.h) • [`p4_tuning.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_tuning.h)

---

## 1. Multi-Zone PSRAM Sampler (`p4_sampler.h`)

Supports up to 32 keygroup/velocity zones in 32 MB PSRAM with 12-voice polyphony, sustain looping, `.sfz` loading from microSD, and **4-point cubic Hermite interpolation** to prevent aliasing artifacts during wide pitch transpositions.

```text
Pitch Ratio:   inc = 2^((midi_note - root_note) / 12) * (zone_sr / engine_sr)
Hermite4(t):   (((c3*t + c2)*t + c1)*t + c0)   where t = pos - floor(pos)
```

### Function-Level API Reference

#### `p4_sampler_init()`, `p4_sampler_load_builtin_epiano()`, `p4_sampler_load_sfz()`
```c
void p4_sampler_init(p4_sampler_t *s, float sample_rate);
bool p4_sampler_load_builtin_epiano(p4_sampler_t *s);
int  p4_sampler_load_sfz(p4_sampler_t *s, const char *sfz_path);
int  p4_sampler_add_zone(p4_sampler_t *s, const p4_sample_zone_t *zone);
```
| Parameter | Type & Range | DSP / Logical Need |
| :--- | :--- | :--- |
| `s` | `p4_sampler_t *` | Sampler state holding up to 32 zone descriptors and 12 active playback voices. |
| `sample_rate` | `float` (`48000.0f`) | Engine sample rate used to compute playback increment `inc` and envelope time constants. |
| `sfz_path` | `const char *` | Path to a microSD `.sfz` text file (`<region>`, `sample=`, `lokey=`, `hikey=`, `pitch_keycenter=`, `lovel=`, `hivel=`, `loop_mode=loop_continuous`, `loop_start=`, `loop_end=`). |
| `zone` | `const p4_sample_zone_t *` | Custom PSRAM float32 zone descriptor for programmatic multi-samples. |

#### `p4_sampler_note_on()`, `p4_sampler_note_off()`, `p4_sampler_process_block()`
```c
void p4_sampler_note_on(p4_sampler_t *s, uint8_t midi_note, float vel01);
void p4_sampler_note_off(p4_sampler_t *s, uint8_t midi_note);
void p4_sampler_process_block(p4_sampler_t *s, float *out_l, float *out_r, size_t n);
```
| Parameter | Type & Range | DSP / Logical Need |
| :--- | :--- | :--- |
| `midi_note` | `uint8_t` (`0..127`) | Matched against `[lo_note..hi_note]` and transposed relative to `root_note`. |
| `vel01` | `float` (`0.0..1.0`) | Scaled to `1..127` for velocity-layer zone selection (`[lo_vel..hi_vel]`) and voice amplitude. |
| `out_l`, `out_r`, `n` | `float *`, `float *`, `size_t` | Additive stereo Core 1 render target (zero heap allocations, safe inside `render_cb`). |

---

## 2. Analog 808/909 Drum Machine (`p4_drums.h`)

Zero-sample physical/analog drum synthesizer providing 8 simultaneous percussion voices with authentic Closed-over-Open hi-hat choking and a shared 6-oscillator metallic square bank (`205.3, 304.4, 369.6, 522.7, 540.0, 800.0 Hz`).

```c
void p4_drums_init(p4_drum_kit_t *dk, float sample_rate);
void p4_drums_trigger(p4_drum_kit_t *dk, p4_drum_id_t id, float vel01);
bool p4_drums_trigger_midi(p4_drum_kit_t *dk, uint8_t midi_note, float vel01);
void p4_drums_set_params(p4_drum_kit_t *dk, p4_drum_id_t id, float tune, float decay, float tone);
void p4_drums_process_block(p4_drum_kit_t *dk, float *out_l, float *out_r, size_t n);
```
| Parameter | Type & Range | DSP / Musical Need |
| :--- | :--- | :--- |
| `id` | `p4_drum_id_t` (`0..7`) | `KICK`, `SNARE`, `CLAP`, `CHH`, `OHH`, `TOM`, `RIM`, `COWBELL`. |
| `midi_note` | `uint8_t` | General MIDI drum map (`36=Kick, 37=Rim, 38=Snare, 39=Clap, 42=CHH, 45=Tom, 46=OHH, 56=Cowbell`). |
| `tune`, `decay`, `tone` | `float` (`0.0..1.0`) | Normalized voice tuning, exponential envelope decay coefficient, and drive/filter brightness. |

---

## 3. Microtonal Scala (`.scl`) Tuning & VCO Drift (`p4_tuning.h`)

```text
Generalized Octave Decomposition:
  rel   = midi_note - base_midi_note
  oct   = floor(rel / num_degrees)
  step  = rel - oct * num_degrees
  cents = oct * period_cents + step_cents + bend_semi * 100 + drift_offset
  freq  = base_freq_hz * 2^(cents / 1200)
```

```c
void  p4_tuning_init(p4_tuning_t *t);
void  p4_tuning_load_preset(p4_tuning_t *t, p4_tuning_preset_t preset);
bool  p4_tuning_load_scl(p4_tuning_t *t, const char *scl_path);
void  p4_tuning_set_drift(p4_tuning_t *t, float drift_cents);
void  p4_tuning_tick_drift(p4_tuning_t *t, float block_sec);
float p4_tuning_note_to_hz(const p4_tuning_t *t, uint8_t midi_note, float bend_semi, uint8_t voice_idx);
```
| Parameter | Type & Range | Mathematical / Logical Need |
| :--- | :--- | :--- |
| `preset` | `p4_tuning_preset_t` | `12TET`, `JUST_5LIMIT`, `PYTHAGOREAN`, `SHRUTI_22` (Indian Raga), `MAQAM_24` (Arabic quarter-tone), or `BOHLEN_PIERCE` (13-step 3:1 tritave). |
| `scl_path` | `const char *` | Loads any standard Scala `.scl` file from microSD (parses both decimal cents like `111.73` and exact ratios like `3/2`). |
| `drift_cents` | `float` (`0.0..25.0`) | Per-voice slow organic VCO thermal drift amplitude (distinct irrational LFO rates `0.07..0.23 Hz` per voice). |
| `voice_idx` | `uint8_t` (`0..15`) | Selects that voice's independent thermal drift phase so chords shimmer like vintage discrete analog polysynths. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_sampler_init()` / `load_builtin_epiano()` / `load_sfz()` / `add_zone()` | Core 0 only (**PSRAM**) | `load_sfz()` performs blocking microSD FATFS reads and allocates `float32` PCM (`192 KB/s` mono) in PSRAM. Calling while `p4_sampler_process_block()` runs on Core 1 risks dangling zone pointers. | Load kits/SFZ instruments at startup or pause/mute the sampler track before reloading; keep total loaded SFZ PCM under `16 MB` to leave PSRAM headroom for DSI double-buffers and FX. |
| `p4_sampler_note_on/off()` & `process_block()` | Core 1 `render_cb` | 4-point Hermite reads 4 consecutive PSRAM floats per active voice per sample (`12` voices ≈ `10–14%` Core 1). Wide upward transpositions (`+24 st`) stride faster across PSRAM cache lines. | Release tails promptly and prefer `<= 8` simultaneous sampler voices when sharing Core 1 with heavy convolution/granular FX. |
| `p4_drums_init/trigger/set_params/process_block` | Core 1 (`< 1 KB` SRAM) | Zero PSRAM usage, very fast (`~3–5%` Core 1 for all 8 voices active). `p4_drums_set_params()` computes exponential decay constants — avoid calling per sample. | Call `p4_drums_set_params()` only on UI/CC change; idle drum voices automatically skip synthesis. |
| `p4_tuning_load_preset()` / `load_scl()` | Core 0 only | `load_scl()` reads microSD via `fopen()`/`fgets()` — strictly Core 0. | Preload `.scl` scales on Core 0 and swap into the engine between blocks. |
| `p4_tuning_tick_drift()` & `note_to_hz()` | Core 1 (control rate) | `p4_tuning_note_to_hz()` calls `powf(2.0f, cents / 1200.0f)`. Calling per sample for 16 voices wastes CPU. | Call `p4_tuning_tick_drift(t, 64.0f / Fs)` and `p4_tuning_note_to_hz()` **once per 64-frame block** (or on `NOTE_ON` / pitch-bend change). |
