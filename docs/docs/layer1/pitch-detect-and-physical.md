---
sidebar_position: 14
title: Pitch Tracker, Physical Models & ES8311 Audio-In
---

# YIN Pitch Tracker, Waveguide Physical Modeling & ES8311 Analog Audio-In

**Headers**: [`p4_pitch_detect.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_pitch_detect.h) • [`p4_physical.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_physical.h) • [`p4_audio.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_audio.h)

Three zero-allocation Layer 1 modules for turning live analog/USB audio into MIDI pitch, synthesizing expressive acoustic bowed/blown/brass waveguides, and capturing audio straight from the Waveshare ESP32-P4's onboard **ES8311 ADC (`I2S_DIN GPIO 11`)**.

---

## 1. Full-Duplex ES8311 Analog Mic / Line-In (`p4_audio.h`)

Enable the Waveshare board's onboard ES8311 ADC alongside the DAC by setting `enable_audio_in = true` in `p4_audio_config_t`:

```c
p4_audio_config_t acfg = {
    .sample_rate       = 48000,
    .block_frames      = 64,
    .volume_pct        = 92,
    .enable_speaker_pa = false,
    .enable_audio_in   = true,  /* Powers up ES8311 ADC + PGA + I2S RX (GPIO 11) */
    .mic_gain_db       = 18,    /* 0..42 dB in 6 dB steps (0 = 18 dB default) */
    .render_cb         = my_render_cb,
};
```

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `esp_err_t p4_audio_set_input_gain(uint8_t mic_gain_db, uint8_t adc_vol_pct)` | Core 0 | Adjusts ES8311 analog PGA gain (`0..42 dB` in `6 dB` steps via `REG_SYSTEM14`) and ADC digital volume (`0..100%` via `REG_ADC17`). |
| `size_t p4_audio_read_in(float *left, float *right, size_t num_frames)` | Core 1 (`IRAM_ATTR`) | Copies the current block's live `[-1.0 .. +1.0]` stereo float32 input from ES8311 I2S RX into `left`/`right`. Zero-fills and returns `0` if `enable_audio_in == false`. |
| `const float *p4_audio_in_left(void)` / `p4_audio_in_right(void)` | Core 1 | Zero-copy pointers to the 16-byte-aligned internal SRAM input buffers for the active DMA block. |

> When `enable_audio_in == false` (default), `es8311_codec.c` powers down the ES8311 ADC and PGA (`REG_SYSTEM0E = 0x62`) so playback-only synths keep an ultra-low noise floor.

---

## 2. Real-Time YIN Pitch & MIDI Note Tracker (`p4_pitch_detect.h`)

Implements the **YIN Cumulative Mean Normalized Difference Function (CMNDF)** with anti-aliased `2×` decimation (`24 kHz` effective rate for `48 kHz` audio) and parabolic sub-sample interpolation (`< 0.5` cent precision across `75 Hz .. 1500 Hz`, covering guitar `E2 = 82.4 Hz` through `G6` and human voice in `~10.6 ms` analysis latency).

### Constants & Structs
```c
#define P4_YIN_BUF_LEN   640   /* 26.6 ms decimated ring @ 24 kHz */
#define P4_YIN_WIN_LEN   256   /* 10.67 ms integration window */
#define P4_YIN_MAX_TAU   320   /* Down to 75 Hz @ 24 kHz */
#define P4_YIN_MIN_TAU   16    /* Up to 1500 Hz @ 24 kHz */

typedef struct {
    float   freq_hz;       /* Detected fundamental in Hz (0.0 if unvoiced) */
    float   confidence;    /* Periodicity confidence [0.0 .. 1.0] (1 - CMNDF min) */
    float   rms;           /* Analysis window RMS [0.0 .. 1.0] */
    uint8_t midi_note;     /* Nearest MIDI note [0 .. 127] (0 if unvoiced) */
    float   cents_err;     /* Deviation from nearest MIDI note [-50.0 .. +50.0] */
    bool    voiced;        /* true when RMS >= gate_rms and CMNDF < threshold */
} p4_pitch_result_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_pitch_detect_init(p4_pitch_detect_t *pd, float sample_rate)` | Core 0 | Initializes tracker (`~3.9 KB`, allocate `static p4_pitch_detect_t`), defaults: `min_hz = 75`, `max_hz = 1400`, `yin_threshold = 0.15`, `gate_rms = 0.012`, `hop_samples = 128` (`5.3 ms`). |
| `void p4_pitch_detect_config(p4_pitch_detect_t *pd, float min_hz, float max_hz, float yin_threshold, float gate_rms)` | Core 0/1 | Sets detection frequency bounds (`65..1600 Hz`), CMNDF threshold (`0.05..0.40`, lower = stricter), and noise-gate RMS floor (`0.001..0.25`). |
| `void p4_pitch_detect_reset(p4_pitch_detect_t *pd)` | Core 0/1 | Clears internal decimation ring and last result. |
| `bool p4_pitch_detect_push(p4_pitch_detect_t *pd, const float *mono, size_t frames)` | Core 1 / Core 0 (`IRAM_ATTR`) | Anti-aliases, `2×`-decimates, and runs YIN analysis every `hop_samples`. Returns `true` when a fresh pitch estimate completed. |
| `void p4_pitch_detect_get(const p4_pitch_detect_t *pd, p4_pitch_result_t *out)` | Core 0/1 | Copies the latest `p4_pitch_result_t`. |
| `uint8_t p4_pitch_hz_to_midi(float freq_hz, float *out_cents_err)` | Core 0/1 | Converts `freq_hz` to nearest MIDI note `[0..127]` and optional `cents_err ∈ [-50..+50]`. |

---

## 3. Acoustic Waveguide Physical Modeling Engine (`p4_physical.h`)

Zero-allocation, `IRAM_ATTR` Core 1 waveguide voice (`~8.5 KB` static state) supporting **3 physical excitation models** driven by continuous pressure/velocity:

```c
typedef enum {
    P4_PHYS_BOWED_STRING = 0, /* Dual nut/bridge string + Helmholtz stick-slip bow table */
    P4_PHYS_FLUTE,            /* Cylindrical air-column bore + cubic embouchure jet (x - x^3) */
    P4_PHYS_BRASS,            /* 2nd-order resonant lip-reed valve + flared bore + bell */
} p4_phys_model_t;

typedef struct {
    p4_phys_model_t model;
    float           pressure;     /* Bow force / breath pressure / lip drive [0.0 .. 1.0] */
    float           position;     /* Bow position / embouchure ratio / lip tension [0.05 .. 0.95] */
    float           damping;      /* High-frequency reflection damping [0.0 .. 0.95] */
    float           brightness;   /* Output body/bell brightness [0.0 .. 1.0] */
    float           breath_noise; /* Rosin / air jet / lip buzz turbulence [0.0 .. 1.0] */
    float           vibrato_hz;   /* Vibrato LFO rate in Hz [0.0 .. 12.0] */
    float           vibrato_depth;/* Vibrato pitch depth in semitones [0.0 .. 1.0] */
} p4_physical_params_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_physical_init(p4_physical_voice_t *v, float sample_rate, p4_phys_model_t model)` | Core 0 | Initializes waveguide delay lines (`P4_PHYS_DELAY_LEN = 1024`, down to `47 Hz` @ `48 kHz`) and loads model-appropriate acoustic defaults. |
| `void p4_physical_set_params(p4_physical_voice_t *v, const p4_physical_params_t *params)` | Core 0/1 | Clamps and updates `model`, `pressure`, `position`, `damping`, `brightness`, `breath_noise`, and vibrato. |
| `void p4_physical_note_on(p4_physical_voice_t *v, float freq_hz, float velocity)` | Core 1 | Sets `freq_hz` (`48..2400 Hz`), `velocity` (`0.05..1.0`), injects a tiny startup impulse into the bore/string, and opens the excitation gate. |
| `void p4_physical_note_off(p4_physical_voice_t *v)` | Core 1 | Releases continuous bow/breath excitation while allowing the resonant body tail to decay naturally (auto-deactivates when silent). |
| `void p4_physical_set_freq(p4_physical_voice_t *v, float freq_hz)` | Core 1 | Smoothly bends waveguide delay length while held (ideal for MPE slide or live guitar/vocal pitch following via `p4_pitch_detect_t`). |
| `void p4_physical_render_add(p4_physical_voice_t *v, float *out, size_t frames)` | Core 1 (`IRAM_ATTR`) | Renders mono waveguide audio using `p4_fastmath.h` (zero Flash-XIP `libm` calls) + 15 Hz DC blocker, **adding** into `out[0..frames-1]`. |

---

## 4. Complete Example: Live Mic / Guitar → YIN Pitch Follower → Bowed String

```c
static p4_pitch_detect_t   s_yin;
static p4_physical_voice_t s_cello;

static void render_cb(float *out_l, float *out_r, size_t nframes,
                      const p4_event_t *events, size_t num_events, void *ctx)
{
    static float in_l[128], in_r[128], mono[128];
    p4_audio_read_in(in_l, in_r, nframes);
    for (size_t i = 0; i < nframes; i++) mono[i] = 0.5f * (in_l[i] + in_r[i]);

    if (p4_pitch_detect_push(&s_yin, mono, nframes)) {
        p4_pitch_result_t res;
        p4_pitch_detect_get(&s_yin, &res);
        if (res.voiced && res.confidence > 0.80f) {
            if (!s_cello.gate) p4_physical_note_on(&s_cello, res.freq_hz, 0.85f);
            else               p4_physical_set_freq(&s_cello, res.freq_hz);
        } else if (s_cello.gate) {
            p4_physical_note_off(&s_cello);
        }
    }

    p4_physical_render_add(&s_cello, out_l, nframes);
    memcpy(out_r, out_l, nframes * sizeof(float));
}
```
