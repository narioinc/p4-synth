---
title: Automation, Patch Morph, Generative & MPE
sidebar_position: 9
---

# Automation, Patch Morph, Generative & MPE

Four expressive sequencing, modulation, and performance-control modules in **Layer 1 (`sdk/layer1`)**:

| Header | Memory (SRAM) | Responsibility |
| :--- | :-: | :--- |
| [`p4_automation.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_automation.h) | `~8.5 KB` | Elektron-style parameter locks (P-Locks) & continuous motion sequencer (16 lanes × 64 steps, undo per lane) |
| [`p4_preset_morph.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_preset_morph.h) | `~1.5 KB` | 4-scene (A/B/C/D) 1D fader & 2D bilinear X/Y patch morpher with per-parameter curves & lock masks |
| [`p4_generative.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_generative.h) | `< 64 B` | Bjorklund Euclidean rhythm generator (64-step), polymetric clock dividers, & Turing Machine shift-register melody generator |
| [`p4_mpe.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_mpe.h) | `< 1 KB` | MIDI Polyphonic Expression (MPE) Lower/Upper zone router (16 voices, per-note PB/Slide/Pressure/Release Vel) |

---

## 1. Parameter Locks & Motion Sequencer (`p4_automation.h`)

Manages up to **`16` independent automation lanes** across up to **`64` steps**, each with a `64`-bit lock bitmask (`uint64_t`), independent lane length (polymetric modulation), stepped or smoothly interpolated playback, live overdub recording, and single-level undo.

### Constants & Structs
```c
#define P4_AUTO_MAX_LANES 16
#define P4_AUTO_MAX_STEPS 64

typedef struct {
    uint16_t param_id;                         /* Target control/parameter ID */
    uint8_t  length;                           /* Active step length [1 .. 64] */
    bool     smooth;                           /* true = linear motion interp; false = stepped p-lock */
    bool     muted;                            /* Bypass lane without erasing locks */
    float    base_value;                       /* Fallback value on unlocked steps [0.0 .. 1.0] */
    uint64_t lock_mask;                        /* Bit s == 1 means step s is locked */
    float    values[P4_AUTO_MAX_STEPS];        /* Locked values [0.0 .. 1.0] */
    uint64_t undo_mask;                        /* Single-level undo snapshot of lock_mask */
    float    undo_values[P4_AUTO_MAX_STEPS];   /* Single-level undo snapshot of values */
} p4_auto_lane_t;

typedef struct {
    p4_auto_lane_t lanes[P4_AUTO_MAX_LANES];
    uint8_t        num_lanes;
    bool           record_armed;               /* When true, live knob turns lock into current_step */
} p4_automation_t;
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `void p4_auto_init(p4_automation_t *a)` | Zeroes all lanes, resets `num_lanes = 0` and `record_armed = false`. Allocate `static p4_automation_t` (never on stack — `~8.5 KB`). |
| `int p4_auto_add_lane(p4_automation_t *a, uint16_t param_id, uint8_t length, float base_value, bool smooth)` | Binds a new lane to `param_id` with `length` (`1..64`), fallback `base_value` (`0.0..1.0`), and `smooth` (`false` = stepped Elektron p-lock, `true` = continuous linear motion interpolation between adjacent locked steps). Returns lane index `0..15`, or `-1` if full. |
| `void p4_auto_set_lock(p4_automation_t *a, int lane_idx, uint8_t step, float value)` | Snapshots `undo_mask`/`undo_values`, sets bit `step % length` in `lock_mask`, and stores `value` (`0.0..1.0`). |
| `void p4_auto_clear_lock(p4_automation_t *a, int lane_idx, uint8_t step)` | Clears bit `step % length` in `lock_mask` so that step reverts to `base_value`. |
| `void p4_auto_clear_lane(p4_automation_t *a, int lane_idx)` | Snapshots undo buffer and clears all locks on `lane_idx` (`lock_mask = 0`). |
| `void p4_auto_undo_lane(p4_automation_t *a, int lane_idx)` | Restores `lock_mask` and `values[]` from `undo_mask` / `undo_values[]`. |
| `void p4_auto_record_live(p4_automation_t *a, uint16_t param_id, uint8_t current_step, float value)` | Finds the lane bound to `param_id`. If `a->record_armed == true`, locks `value` at `current_step`; otherwise updates `base_value` without overwriting existing step locks. |
| `float p4_auto_eval(const p4_automation_t *a, int lane_idx, uint8_t step, float step_frac)` | Evaluates effective `[0.0..1.0]` parameter value at `step` (wrapped modulo `length`) and sub-step fraction `step_frac ∈ [0.0, 1.0)`. Returns `base_value` if muted or unlocked; interpolates between surrounding locks if `smooth == true`. |

---

## 2. Macro Scene & 2D X/Y Patch Morphing (`p4_preset_morph.h`)

Captures up to **`4` complete synth parameter snapshots (`A, B, C, D`)** of up to **`64` parameters** and blends them smoothly in 1D (fader) or 2D (bilinear X/Y touch pad).

### Constants, Enum & Struct
```c
#define P4_MORPH_MAX_PARAMS 64
#define P4_MORPH_MAX_SCENES 4

typedef enum {
    P4_MORPH_CURVE_LINEAR = 0, /* Straight linear blend: t */
    P4_MORPH_CURVE_SMOOTHSTEP, /* S-curve: 3*t^2 - 2*t^3 (slow near corners) */
    P4_MORPH_CURVE_EXP,        /* Exponential swell: t^2 (stays near A until late) */
    P4_MORPH_CURVE_STEP,       /* Discrete snap at 0.5 (for waveform/mode switches) */
} p4_morph_curve_t;

typedef struct {
    uint8_t          num_params;
    float            scenes[P4_MORPH_MAX_SCENES][P4_MORPH_MAX_PARAMS];
    p4_morph_curve_t curves[P4_MORPH_MAX_PARAMS];
    bool             locked[P4_MORPH_MAX_PARAMS]; /* true = hold Scene A value */
} p4_preset_morph_t;
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `void p4_morph_init(p4_preset_morph_t *m, uint8_t num_params)` | Initializes morpher for `num_params` (`1..64`), defaulting all curves to `P4_MORPH_CURVE_LINEAR` and `locked = false`. |
| `void p4_morph_capture_scene(p4_preset_morph_t *m, uint8_t scene_idx, const float *params)` | Copies `params[0..num_params-1]` into scene slot `scene_idx` (`0=A`, `1=B`, `2=C`, `3=D`). |
| `void p4_morph_set_param_rule(p4_preset_morph_t *m, uint8_t param_idx, p4_morph_curve_t curve, bool locked)` | Sets per-parameter interpolation `curve` and `locked` flag (`true` excludes parameter from morphing, e.g., master volume or tuning). |
| `void p4_morph_eval_1d(const p4_preset_morph_t *m, float t, float *out_params)` | Evaluates 1D morph from Scene `A` (`t = 0.0f`) to Scene `B` (`t = 1.0f`), applying each parameter's curve and lock rule into `out_params[0..num_params-1]`. |
| `void p4_morph_eval_xy(const p4_preset_morph_t *m, float x, float y, float *out_params)` | Evaluates 2D bilinear interpolation across corners `A(0,0)`, `B(1,0)`, `C(0,1)`, `D(1,1)` after applying each parameter's curve to `x` and `y`. |

---

## 3. Generative & Euclidean Pattern Engine (`p4_generative.h`)

### Structs
```c
#define P4_GEN_MAX_STEPS 64

typedef struct {
    uint16_t reg;            /* 16-bit shift register state */
    uint8_t  length;         /* Loop length in steps [2 .. 16] */
    float    lock_prob;      /* 0.0 = locked loop, 0.5 = random walk, 1.0 = double-length inverted loop */
    uint8_t  root_note;      /* Scale root MIDI note (e.g., 48 = C3) */
    uint16_t scale_mask;     /* 12-bit pitch-class mask (bit 0 = root .. bit 11 = M7) */
    uint8_t  octave_span;    /* Melodic range in octaves [1 .. 4] */
    uint32_t rng_state;
} p4_turing_t;

typedef struct {
    uint8_t  divider;        /* Clock ticks per output step [1 .. 32] */
    uint8_t  counter;        /* Current tick counter */
    uint8_t  step;           /* Current step index [0 .. length-1] */
    uint8_t  length;         /* Pattern length [1 .. 64] */
    uint64_t pattern;        /* 64-bit Bjorklund trigger mask */
} p4_euclid_track_t;
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `uint64_t p4_gen_euclidean(uint8_t pulses, uint8_t steps, uint8_t rotation)` | Computes a Bjorklund/Bresenham Euclidean rhythm with `pulses` (`0..steps`) distributed evenly across `steps` (`1..64`), rotated circularly by `rotation` (`0..steps-1`). Returns a 64-bit mask where bit `i == 1` triggers on step `i`. |
| `void p4_euclid_track_init(p4_euclid_track_t *t, uint8_t pulses, uint8_t steps, uint8_t rotation, uint8_t divider)` | Initializes a polymetric track using `p4_gen_euclidean(pulses, steps, rotation)` clocked every `divider` (`1..32`) master ticks. |
| `bool p4_euclid_track_tick(p4_euclid_track_t *t)` | Advances the track by one master clock tick; returns `true` on divided steps where `(t->pattern >> t->step) & 1ULL`. |
| `void p4_turing_init(p4_turing_t *tm, uint32_t seed, uint8_t length, uint8_t root_note, uint16_t scale_mask)` | Initializes a Music Thing Turing Machine shift register with non-zero `seed`, loop `length` (`2..16`), `root_note` (`0..127`), and 12-bit `scale_mask` (e.g., `0x05AD` natural minor, `0x0AB5` major, `0x0295` minor pentatonic). |
| `uint8_t p4_turing_step(p4_turing_t *tm)` | Rotates the shift register by 1 bit, probabilistically flips the recycled MSB according to `tm->lock_prob`, and returns a scale-quantized MIDI note (`0..127`) spanning `tm->octave_span` octaves above `root_note`. |
| `float p4_turing_cv(const p4_turing_t *tm)` | Returns normalized `[0.0f .. 1.0f]` stepped modulation CV derived from the top 8 bits of `tm->reg`. |

---

## 4. MPE (MIDI Polyphonic Expression) Router (`p4_mpe.h`)

Implements the MIDI Association **MPE specification** for controllers like **Roli Seaboard**, **LinnStrument**, **Expressive E Osmose**, and **Ableton Push 3**.

### Constants, Enums & Structs
```c
#define P4_MPE_MAX_VOICES 16

typedef struct {
    bool     active;
    uint8_t  channel;          /* MPE member channel (0-indexed: 1..14) */
    uint8_t  note;             /* Base MIDI note [0 .. 127] */
    float    velocity;         /* Strike velocity [0.0 .. 1.0] */
    float    release_vel;      /* Lift / release velocity [0.0 .. 1.0] */
    float    pitch_bend_semi;  /* Per-note pitch bend in semitones (default ±48) */
    float    slide;            /* Per-note Y-axis timbre (CC 74) [0.0 .. 1.0] */
    float    pressure;         /* Per-note Z-axis Channel Pressure [0.0 .. 1.0] */
    uint32_t age;
} p4_mpe_voice_t;

typedef enum {
    P4_MPE_EVT_NOTE_ON = 0,
    P4_MPE_EVT_NOTE_OFF,
    P4_MPE_EVT_EXPRESSION,     /* Per-note PB, Slide (CC74), or Pressure updated */
} p4_mpe_evt_type_t;

typedef void (*p4_mpe_cb_t)(p4_mpe_evt_type_t type, uint8_t voice_idx,
                            const p4_mpe_voice_t *voice, void *user_ctx);
```

### Functions

| Function | Arguments & Behavior |
| :--- | :--- |
| `void p4_mpe_init(p4_mpe_t *mpe, float member_pb_semitones)` | Initializes a standard Lower Zone (`master_ch = 0` / Ch 1, `member_lo = 1..15` / Ch 2–16, `member_pb_range = member_pb_semitones` e.g. `48.0f`, `master_pb_range = 2.0f`). |
| `void p4_mpe_configure_zone(p4_mpe_t *mpe, bool upper_zone, uint8_t member_count, float member_pb_semi, float master_pb_semi)` | Configures Lower (`upper_zone = false`, Ch 1 master + `member_count` ascending channels) or Upper Zone (`upper_zone = true`, Ch 16 master + `member_count` descending channels) and independent pitch-bend ranges. |
| `void p4_mpe_set_callback(p4_mpe_t *mpe, p4_mpe_cb_t cb, void *user_ctx)` | Registers callback invoked on every `P4_MPE_EVT_NOTE_ON`, `P4_MPE_EVT_NOTE_OFF`, or `P4_MPE_EVT_EXPRESSION` update. |
| `void p4_mpe_process_midi(p4_mpe_t *mpe, uint8_t status, uint8_t d1, uint8_t d2)` | Feeds raw 3-byte MIDI messages. Master-channel PB/CC74/Pressure/CC64 update global master state; member-channel Note On/Off, Pitch Bend (`0xE0`), Timbre (`CC 74`), and Channel Pressure (`0xD0`) route to the owning voice and invoke `cb`. |
| `float p4_mpe_voice_freq_hz(const p4_mpe_t *mpe, uint8_t voice_idx)` | Computes `440.0f * 2^((note + pitch_bend_semi + master_pb_semi - 69) / 12)` in Hz for `voice_idx`. |

---

## 5. Complete Integration Example

```c
static p4_automation_t   s_auto;
static p4_preset_morph_t s_morph;
static p4_turing_t       s_turing;
static p4_euclid_track_t s_kick_trk;

void init_expressive_engine(void)
{
    /* 1. Polymetric 12-step smooth cutoff motion lane */
    p4_auto_init(&s_auto);
    int cutoff_lane = p4_auto_add_lane(&s_auto, 0, 12, 0.45f, true);
    p4_auto_set_lock(&s_auto, cutoff_lane, 0, 0.90f);
    p4_auto_set_lock(&s_auto, cutoff_lane, 6, 0.20f);

    /* 2. 2D X/Y patch morpher with locked master volume (param 0) */
    p4_morph_init(&s_morph, 8);
    p4_morph_set_param_rule(&s_morph, 0, P4_MORPH_CURVE_LINEAR, true);
    p4_morph_set_param_rule(&s_morph, 1, P4_MORPH_CURVE_SMOOTHSTEP, false);

    /* 3. Euclidean E(5,16) kick + C-minor 8-step Turing melody */
    p4_euclid_track_init(&s_kick_trk, 5, 16, 0, 1);
    p4_turing_init(&s_turing, 0xC0FFEE12u, 8, 48, 0x05AD);
    s_turing.lock_prob = 0.08f; /* Gently evolving riff */
}
```

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_auto_*` | Core 1 (`~8.5 KB` SRAM) | Never allocate `p4_automation_t` on a task stack (`> 8 KB` overflows Core 1 stack!). `p4_auto_eval()` scans locked steps on smooth lanes. | Allocate `static p4_automation_t`; evaluate active lanes **once per 64-frame block** (`750 Hz`) rather than per sample. |
| `p4_morph_*` | Core 1 or Core 0 (`~1.5 KB` SRAM) | Evaluating all `64` parameters with `SMOOTHSTEP`/`EXP` curves every sample wastes CPU. | Call `p4_morph_eval_xy()` only when `(x, y)` changes (or once per 64-frame block) and set `locked = true` for static parameters. |
| `p4_gen_euclidean()` & `p4_turing_*` | Core 0 or Core 1 (`< 64 B` SRAM) | O(steps) integer loop (`< 1 µs`), safe on either core. | Cache the returned `uint64_t` bitmask and recompute `p4_gen_euclidean()` only when `pulses`/`steps`/`rotation` changes. |
| `p4_mpe_*` | Core 0/1 (`< 1 KB` SRAM) | `p4_mpe_voice_freq_hz()` invokes `powf(2.0f, ...)`; calling per sample across 16 voices burns `~5%` Core 1. | Call `p4_mpe_voice_freq_hz()` **once per 64-frame block** (or inside the MPE callback) and cache the voice phase increment `dphi`. |
