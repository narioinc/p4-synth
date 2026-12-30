---
sidebar_position: 12
title: Advanced Wavetable Engine & UI Kit
---

# Advanced Wavetable Synthesis & UI Widget Kit (`p4_wavetable.h` & `p4_wt_ui.h`)

**Headers**: [`p4_wavetable.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wavetable.h) • [`p4_wt_ui.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_wt_ui.h)  
**Reference Firmware**: [`examples/p4-prism/`](https://github.com/narioinc/p4-synth/tree/main/examples/p4-prism) (**P4-PRISM**)

P4-Synth's Layer 1 wavetable engine combines **parametric wave sections**, **hand-drawn freehand waveforms**, **6-stage mathematical & musical guardrails**, **Real-FFT 8-octave anti-Gibbs mipmaps**, **10 phase/amplitude warp modes**, **7× stereo unison + phase-locked sub**, **zero-click double-buffered A/B live editing**, and **5 ready-to-use RGB565 touchscreen UI widgets**.

---

## 1. Constants & Core Enumerations (`p4_wavetable.h`)

```c
#define P4_WT_FRAME_LEN       2048  /* Standard 2048-sample single-cycle frame */
#define P4_WT_FRAME_STRIDE    2064  /* 2048 + 1 guard sample + 15 pad = 129 x 64B cache lines */
#define P4_WT_MIP_LEVELS      8     /* 8-octave Nyquist band-limited mipmap pyramid */
#define P4_WT_MAX_FRAMES      256
#define P4_WT_MAX_SECTIONS    16    /* Max piecewise wave sections per editable frame */
#define P4_WT_EDIT_HARMONICS  64    /* Interactive FFT harmonic/phase bar count */
#define P4_WT_MAX_UNISON      7     /* Up to 7 stereo unison lanes per oscillator voice */
```

| Enum | Values | Meaning |
| :--- | :--- | :--- |
| **`p4_wt_warp_mode_t`** | `P4_WT_WARP_NONE`, `BEND`, `SYNC`, `FOLD`, `BEND_PINCH`, `MIRROR`, `SYNC_WIN`, `PWM`, `FLIP`, `FM_PM`, `QUANTIZE` | 10 real-time phase/amplitude warps (`FM_PM` uses audio-rate `fm_in`; `SYNC_WIN` is 100% click-free half-sine windowed sync). |
| **`p4_wt_morph_mode_t`** | `P4_WT_MORPH_LINEAR`, `CUBIC`, `STEP` | Trilinear sample×frame×mip, 4-frame Catmull-Rom smooth morph, or discrete PPG-style frame stepping. |
| **`p4_wt_detune_curve_t`** | `P4_WT_DETUNE_LINEAR`, `SUPER`, `EXP` | Uniform linear, center-weighted Supersaw, or wide exponential unison detune distribution. |
| **`p4_wt_sub_shape_t`** | `P4_WT_SUB_OFF`, `SINE`, `TRI`, `SAW`, `PULSE` | Phase-locked sub-oscillator waveform (`sub_octave ∈ {-2, -1, 0}`). |
| **`p4_wt_sec_type_t`** | `TENSION`, `SMOOTHSTEP`, `COSINE`, `SINE_LOBE`, `PULSE_STEP`, `TRI_PEAK`, `MONOTONE_CUBIC` | 7 mathematical curve laws for piecewise parametric wave sections. |
| **`p4_wt_guard_preset_t`** | `P4_WT_GUARD_SILKY`, `CRISP`, `RAW_CHIP`, `CUSTOM` | Curated presets for the 6-stage Core 0 anti-click/anti-Gibbs guardrail pipeline. |
| **`p4_wt_section_preset_t`** | `SINE`, `WARM_SAW`, `ASYM_PULSE`, `SUB_TRI`, `SHARKFIN`, `FORMANT_PINCH`, `REESE_NOTCH`, `FM_PLUCK`, `FOLDED_ROAR`, `NES_PULSE25`, `STAIRS_4BIT`, `VOCAL_VOWEL` | 12 built-in single-cycle parametric wave presets. |

---

## 2. Parametric Wave Sections & 6-Stage Guardrails

### Structs
```c
typedef struct {
    float            x_end;    /* Normalized section end phase (0.0 .. 1.0]; last == 1.0 */
    float            y_start;  /* Start amplitude [-1.0 .. +1.0] */
    float            y_end;    /* End amplitude   [-1.0 .. +1.0] */
    float            tension;  /* Curve bend / skew / lobe intensity [-1.0 .. +1.0] */
    uint8_t          lobes;    /* Half-cycle count [1 .. 8] for P4_WT_SEC_SINE_LOBE */
    p4_wt_sec_type_t type;
} p4_wt_section_t;

typedef struct {
    p4_wt_seam_mode_t seam_mode;    /* NONE, ZERO_LOCK (y(0)=y(2048)=0), CYCLIC_BRIDGE (C0/C1) */
    uint16_t          seam_samples; /* 8..128 samples eased across cyclic boundary */
    uint16_t          slew_samples; /* 0..24 samples micro-ease for vertical cliffs */
    uint8_t           sg_passes;    /* 0..3 passes of circular 7-tap Savitzky-Golay smooth */
    uint8_t           snap_x_div;   /* 0=off, or 8/16/32 horizontal grid snap */
    uint8_t           snap_y_div;   /* 0=off, or 8/16 vertical quantization levels */
    p4_wt_symmetry_t  symmetry;     /* NONE, MIRROR (even), INVERT (odd half-wave) */
    bool              remove_dc;    /* Enforce exact zero mean */
    bool              phase_align;  /* Rotate harmonics so fundamental H1 starts at phase 0 */
    bool              anti_gibbs;   /* 12% raised-cosine spectral shoulder in FFT mip baker */
    p4_wt_norm_mode_t norm_mode;    /* NONE, PEAK (0.94), RMS (0.48 w/ 0.95 soft ceiling) */
} p4_wt_guardrail_cfg_t;
```

### Authoring, FFT, Guardrail & WAV I/O Functions (Core 0)

| Function | Arguments & Behavior |
| :--- | :--- |
| `bool p4_wt_editable_init(p4_wt_editable_t *ed, uint16_t num_frames)` / `p4_wt_editable_free(ed)` | Allocates double-buffered A/B 64-byte-aligned PSRAM mip pyramids (`mip_slots[0..1]`), `raw_frames`, and `sec_lists` for `num_frames` (`1..256`; `16` frames = `2.0 MB` PSRAM). |
| `void p4_wt_guardrails_preset(p4_wt_guardrail_cfg_t *cfg, p4_wt_guard_preset_t preset)` | Fills `cfg` with `SILKY`, `CRISP`, or `RAW_CHIP` parameters. |
| `void p4_wt_sections_preset(p4_wt_section_list_t *list, p4_wt_section_preset_t preset)` | Populates `list` from one of the 12 built-in section presets. |
| `void p4_wt_eval_sections(const p4_wt_section_list_t *list, float *out_2048)` | Evaluates `list->sections[0..num_sections-1]` into a `2048`-sample float buffer. |
| `void p4_wt_apply_guardrails(float *frame_2048, const p4_wt_guardrail_cfg_t *cfg)` | Runs all 6 guardrail stages in place (`< 0.15 ms`): symmetry, grid snap, cyclic seam closure, cliff slew easing, circular Savitzky-Golay smoothing, DC removal, H1 phase alignment, and peak/RMS normalization. |
| `void p4_wt_frame_to_harmonics(const float *frame_2048, float *mag_out, float *phase_out, uint16_t num_h)` | Extracts `H1..H(num_h)` magnitudes (`[0..1]`) and phases (`[-pi..+pi]`) via packed `N/2` 2048-pt Real FFT. |
| `void p4_wt_harmonics_to_frame(const float *mag, const float *phase, uint16_t num_h, float *out_2048)` | Synthesizes a `2048`-sample cycle from `mag`/`phase` via Real IFFT. |
| `bool p4_wt_editable_commit_frame(p4_wt_editable_t *ed, uint16_t frame_idx)` | Runs `raw_frames[frame_idx]` → guardrails → 8-octave anti-Gibbs FFT mipmaps into the inactive A/B slot (`< 0.9 ms`), then atomically flips `frame_slot[frame_idx]` and bumps `edit_gen` for zero-click Core 1 crossfading. |
| `bool p4_wt_editable_commit_sections(ed, frame_idx)` / `commit_harmonics(ed, frame_idx)` | Evaluates `sec_lists[frame_idx]` or `harm_mag`/`harm_phase` into `raw_frames[frame_idx]` and commits atomically. |
| `void p4_wt_editable_sync_harmonics(p4_wt_editable_t *ed, uint16_t frame_idx)` | Refreshes `ed->harm_mag[0..63]` and `ed->harm_phase[0..63]` from active baked `frame_idx`. |
| `bool p4_wt_editable_load_preset(ed, frame_idx, preset)` / `load_factory_bank(ed, bank_idx)` | Loads a single section preset (`0..11`) or a complete 16-frame factory bank (`0`=Analog Morph, `1`=Formant/Vocal, `2`=FM/Metallic, `3`=Chip/Growl). |
| `void p4_wt_editable_set_guard_preset(ed, preset)` / `copy_frame(ed, src, dst)` | Switches guardrail preset and re-bakes `selected_frame` / copies waveform + sections between frames. |
| `bool p4_wt_editable_morph_fill(p4_wt_editable_t *ed, uint16_t f_start, uint16_t f_end, bool spectral)` | Interpolates all intermediate frames `(f_start .. f_end)` using time-domain crossfade (`spectral = false`) or spectral magnitude + shortest-arc phase morph (`spectral = true`). |
| `bool p4_wt_bank_bake_mipmaps(p4_wavetable_bank_t *bank, bool anti_gibbs, bool phase_align)` | Bakes 8-octave mipmaps for every frame in a standalone `p4_wavetable_bank_t`. |
| `bool p4_wt_bank_load_sd(bank, wav_path)` / `p4_wt_bank_save_sd_wav(bank, wav_path)` | Imports/exports Serum/Vital-compatible 16-bit 2048-sample-frame `.wav` tables (with `clm ` chunk). |
| `const float *p4_wt_bank_frame_ptr(const p4_wavetable_bank_t *bank, uint8_t mip, uint16_t frame_idx)` | Safe stride-aware pointer helper into `bank`. |
| `const char *p4_wt_warp_name(...)` / `sec_type_name(...)` / `guard_name(...)` / `preset_name(...)` | Short display labels for UI selectors. |

---

## 3. Core 1 Unison + Sub Wavetable Voice (`p4_wt_voice_t`)

`p4_wt_voice_t` holds public mutable controls (`morph`, `warp`, `warp_mode`, `morph_mode`, `sub_shape`, `sub_octave`, `sub_level`, `phase_rand`) plus 16-byte-aligned SoA `Q0.32` phase accumulators (`u_ph[8]`) and live-edit crossfade tracking.

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_wt_voice_init(p4_wt_voice_t *v, const p4_wavetable_bank_t *bank, float sample_rate)` | Core 0 | Binds `v` to `bank` (`&ed.bank`), initializes 1-voice unison, `morph = 0`, `warp = 0`, `P4_WT_MORPH_LINEAR`. |
| `void p4_wt_voice_set_unison(p4_wt_voice_t *v, uint8_t voices, float detune_cents, p4_wt_detune_curve_t curve, float spread, float center_blend)` | Core 0/1 | Configures `voices` (`1..7`), `detune_cents` (`0..100`), `curve`, stereo `spread` (`0..1`), and `center_blend` (`0..1`, `1.0` = equal, `0.2` = center-heavy). Recomputes per-lane ratios and stereo pans. |
| `void p4_wt_voice_note_on(p4_wt_voice_t *v, float freq_hz, uint32_t rng_seed)` | Core 1 | Initializes unison phases (`phase_rand = 0` → laser-locked; `1.0` → randomized via `rng_seed`) and resets phase-locked sub-oscillator. |
| `void p4_wt_voice_process_block(p4_wt_voice_t *v, float freq_hz, const float *fm_in, float *out_l, float *out_r, size_t nframes, bool accumulate)` | Core 1 (`IRAM_ATTR`) | Renders `nframes` of stereo unison + sub audio. Block-hoists mipmap/frame pointers so both active `2064`-float frames (`16.5 KB`) stay in L1 D-Cache; auto-crossfades across 64 samples whenever `bank->edit_gen` increments. `fm_in` (may be `NULL`) drives `P4_WT_WARP_FM_PM`. Adds if `accumulate == true`, else overwrites. |
| `void p4_wt_preview_warped_cycle(const p4_wavetable_bank_t *bank, float morph, p4_wt_warp_mode_t warp_mode, float warp, float *out_pts, int num_pts)` | Core 0 | Evaluates one cycle of the active `morph + warp` waveform into `out_pts[0..num_pts-1]` for UI scopes. |

*(Legacy v1 single-oscillator API `p4_wt_bank_init_builtin`, `p4_wt_bank_free`, `p4_wt_osc_init`, `p4_wt_osc_process` remains 100% supported.)*

---

## 4. Ready-to-Use Wavetable UI Widget Kit (`p4_wt_ui.h`)

All 5 widgets share `p4_wt_ui_theme_t` (`p4_wt_ui_theme_default()`) and accept standard `p4_touch_event_t` events:

| Widget | Init / Draw / Touch Signatures | Interaction & Behavior |
| :--- | :--- | :--- |
| **3D Isometric Cascade** | `p4_ui_wt_3d_init(v, rect)`<br/>`p4_ui_wt_3d_draw(v, bank)`<br/>`bool p4_ui_wt_3d_touch(v, ev)` | Renders `v->max_slices` (`4..32`, default `16`) with 1D horizon occlusion and active morph highlight. Touch drag updates `v->warp` (X) and `v->morph` (Y). |
| **Freehand & Section Wave Editor** | `p4_ui_wt_editor_init(w, rect)`<br/>`p4_ui_wt_editor_draw(w, ed)`<br/>`bool p4_ui_wt_editor_touch(w, ed, ev)`<br/>`bool p4_ui_wt_editor_cycle_sec_type(w, ed)`<br/>`bool p4_ui_wt_editor_split_section(w, ed)` | Switches between `P4_WT_EDIT_FREEHAND` (smoothstroke finger drawing) and `P4_WT_EDIT_SECTIONS` (draggable breakpoint nodes + tension handles). Every edit auto-commits through guardrails → 8-mip FFT → atomic A/B swap. |
| **FFT Harmonic Painter** | `p4_ui_wt_harmonics_init(h, rect, bars)`<br/>`p4_ui_wt_harmonics_draw(h, ed)`<br/>`bool p4_ui_wt_harmonics_touch(h, ed, ev)` | Interactive `H1..H64` magnitude bars (`bars = 16/32/64`) + optional bipolar phase strip (`show_phase = true`) synced live via IFFT. |
| **Live Pre/Post-Warp Scope** | `p4_ui_wt_draw_warp_scope(rect, bank, morph, warp_mode, warp, theme)` | Draws pre-warp ghost trace behind the live post-warp cycle preview. |
| **Keyframe Filmstrip** | `p4_ui_wt_draw_filmstrip(rect, ed, live_morph, theme)`<br/>`int p4_ui_wt_touch_filmstrip(rect, ed, ev)` | Displays miniature live thumbnails of all keyframes with `live_morph` playhead badge; tapping selects `ed->selected_frame` and calls `p4_wt_editable_sync_harmonics()`. |

---

## 5. Hardware & Real-Time Optimization Caveats

| Operation | Core / Memory | Caveat & Best Practice |
| :--- | :--- | :--- |
| `p4_wt_editable_init()` (`16` frames) | Core 0 (**`2.0 MB` PSRAM**) | Allocates two 64-byte-aligned A/B pyramids (`8 mips × 16 × 2064 × 4 B × 2`). Safe for dual-oscillator synths (`4.0 MB` out of `32 MB` PSRAM). |
| `p4_wt_editable_commit_*()` / `morph_fill()` | **Core 0 only** | Runs 2048-pt Real-FFT (`~0.85 ms`/frame). Never call from Core 1 `render_cb`. |
| `p4_wt_voice_process_block()` | Core 1 (`IRAM_ATTR`) | Share one `p4_wavetable_bank_t` across all polyphonic voices; `6` voices × `5` unison (`30` oscs) uses `~18–24%` Core 1 @ `48 kHz`. |
