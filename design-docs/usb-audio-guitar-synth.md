# USB Audio Input & Guitar-to-Synth FX Engine (Internal Design & Layer 1 SDK Spec)

Turning the **P4-One** into a real-time **guitar-oriented synthesizer & multi-FX processor** (in the spirit of the *BOSS SY-200*, *EHX Synth9*, *Meris Enzo*, and *Korg MS-20 ESP*) — **without** converting guitar notes into MIDI — is **100% feasible** on the ESP32-P4 and fits naturally into the existing Layer 1 SDK.

Instead of fragile pitch-to-MIDI note detection, the dry guitar audio waveform itself is reshaped, frequency-divided, envelope-filtered, ring-modulated, vocoded, and granularized in real time at **`48 kHz`**, preserving every bend, slide, palm mute, harmonic, and polyphonic chord with **`~6–8 ms`** round-trip latency.

---

## 1. Feasibility & Hardware Budget (ESP32-P4 + Waveshare Rev 1.2)

| Capability | P4-One Hardware | Guitar-to-Synth Requirement | Verdict |
| :--- | :--- | :--- | :---: |
| **USB Audio Input** | ESP32-P4 USB-OTG Host (`usb_host` library, ISO IN/OUT endpoints) | Class-compliant **UAC 1.0** USB guitar interface (`48 kHz`, 16-bit mono/stereo) | **Supported** |
| **DSP Compute** | Dual-core `400 MHz` RISC-V + PIE 128-bit SIMD + FPU (Core 1 dedicated) | Gate + Comp + Sub-Divider + Wavefolder + ZDF Filter + RingMod + Chorus/Reverb | **~18–35% Core 1** |
| **Delay / Granular RAM** | `32 MB` 200 MHz Hex-PSRAM | Stereo shimmer, granular freeze buffers, spectral delay, IR cab/reverb | **Abundant** |
| **Round-Trip Latency** | `1 ms` USB ISO + `2–3 ms` jitter ring + `1.33 ms` (`64`-frame) I2S DMA | `< 10 ms` feels instantaneous under the fingers | **`~6–8 ms`** |
| **Coexistence with USB-MIDI** | Single `usb_host_install()` supports multiple class clients + USB hubs | Run USB Audio Interface + USB-MIDI foot controller simultaneously | **Supported** |

### Verified Target Device: NUX Mighty Plug Pro (`1fc9:8260`, `NUX NMP-03`)
Dumped live via `lsusb -v` & ALSA `/proc/asound`:
- **USB Speed:** High-Speed USB 2.0 (`480 Mbps`) — **UAC 2.0** (`bcdADC = 2.00`, `bInterfaceProtocol = 0x20`)
- **Clock Source:** Internal fixed clock @ **`48,000 Hz`** (exact 1:1 match with Layer 1 audio engine!)
- **Capture (Dry Guitar IN → ESP32-P4):**
  - `Interface 1, Alt 1` → `EP 3 IN (0x83)`, Isochronous SYNC, `wMaxPacketSize = 392 B`, `bInterval = 4` (`1000 µs` / 1 ms)
  - Format: **`S32_LE`** (`2 channels`, `bSubslotSize = 4`, `bBitResolution = 24`) → 48 frames/ms = `384 B/ms`
- **Playback (Optional ESP32-P4 → NUX Headphones):**
  - `Interface 2, Alt 1` → `EP 1 OUT (0x01)` (`S32_LE`, 2 ch, 48 kHz) + `EP 1 IN (0x81)` 4-byte ASYNC feedback
- **Built-in USB-MIDI:** `Interface 4, Alt 0` (`EP 2 IN/OUT`, 512 B Bulk)
- **Important Waveshare Rev 1.2 USB Host Note:** Because `NUX NMP-03` is **High-Speed (`480 Mbps`)**, the ESP32-P4 DWC2 host controller must stay in **native High-Speed mode** (do **not** call `usb_dwc_ll_hcfg_set_fsls_supp_only()`). Both ESP32-P4 USB-OTG and the Waveshare CH334 hub are High-Speed, so NMP-03 enumerates cleanly behind the hub with zero split-transaction issues.

### Other Compatible USB Guitar Interfaces (UAC 1.0 & UAC 2.0)
- **Behringer UMC22 / UM2 / UMC202HD**, **Steinberg UR12**, **M-Audio M-Track Solo**
- **Focusrite Scarlett Solo / 2i2**, **IK Multimedia iRig HD / HD 2**, generic 1/4" USB guitar cables

> **Zero-Dongle Alternative (ES8311 Analog Input):** `p4_audio.h` already supports `enable_audio_in = true` (`p4_audio_in_left()` / `p4_audio_in_right()`) for the onboard ES8311 ADC. Passive guitar pickups (`~10 kΩ` source impedance) just need a tiny external **Hi-Z JFET/op-amp buffer (`1 MΩ` input)** before feeding the ES8311 line-in. A USB guitar interface includes that Hi-Z preamp, gain knob, and 48 kHz ADC in one box.

---

## 2. Signal Flow & Clock-Domain Architecture

A critical real-world detail when taking audio **in** over USB and sending audio **out** through the Waveshare **ES8311 I2S DAC** is **clock drift**: the USB interface's `48 kHz` crystal and the ESP32-P4's I2S APLL crystal will differ by `±20–100 ppm` (`1–5 samples/sec`), which would cause a click every few seconds without compensation.

Layer 1 already has the lock-free stereo ring buffer (`sdk/layer1/audio/p4_usb_audio.c`). Adding a **USB Audio Class 1.0 Host client** (`p4_usb_audio_host.c`) plus a **lightweight drift-compensating fractional resampler** solves this cleanly:

```text
  [Electric Guitar (Dry Hi-Z)]
               │
               ▼
  ┌─────────────────────────────┐
  │  USB Guitar Interface       │  (UAC 1.0, 48 kHz S16/S24, 1 ms ISO IN packets)
  └────────────┬────────────────┘
               │ USB-OTG Host (Core 0: p4_usb_audio_host.c, shared with p4_usb_midi.c)
               ▼
  ┌─────────────────────────────┐
  │  Lock-Free SPSC Ring Buffer │  (existing p4_usb_audio.c, 256–512 frame target fill)
  └────────────┬────────────────┘
               │ Core 1 (Hard-RT, 64-frame blocks @ 48 kHz)
               ▼
  ┌─────────────────────────────┐
  │  PI-Controlled Drift ASRC   │  (4-pt Hermite interpolation, ratio = 1.0 ± 0.002)
  └────────────┬────────────────┘
               │
               ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  INPUT CONDITIONING: High-Pass (60 Hz) → Soft Noise Gate → Opto Comp│
  └──────┬──────────────────────────┬───────────────────────────────────┘
         │ Dry Path                 │ Synth-Conversion Path (Parallel Voices)
         │                          ├──► Sub-Octave Divider (-1 / -2 oct, PLL/FF)
         │                          ├──► Wavefolder / Dynamic PWM / Saw Shaper
         │                          ├──► Envelope-Followed ZDF Resonant Filter
         │                          ├──► Audio-Rate Ring Mod / FM Carrier
         │                          ├──► Guitar-Driven Vocoder / Formant Bank
         │                          └──► Pitch Shimmer / Granular Freeze (PSRAM)
         ▼                          ▼
  ┌─────────────────────────────────────────────────────────────────────┐
  │  PARALLEL WET/DRY MIXER → Layer 1 Stereo FX (Chorus / Delay / Rev)  │
  └────────────┬───────────────────────────────────────┬────────────────┘
               │                                       │ (Optional Mode B)
               ▼                                       ▼
    Waveshare ES8311 Out                    USB Interface ISO OUT
    (3.5mm Headphone / Speaker)             (Zero clock drift — same clock!)
```

- **Mode A (USB In → ES8311 Out):** Uses the PI-controlled Hermite resampler (`< 0.5%` Core 1 CPU) to absorb crystal drift seamlessly with zero clicks.
- **Mode B (USB In → USB Out):** Streams processed stereo wet+dry audio right back to the USB interface's balanced 1/4" outputs / headphone jack via UAC1 ISO OUT — both directions share the USB interface's single clock (zero drift, pro studio I/O).

---

## 3. Audio-to-Synth DSP Techniques (No Pitch-to-MIDI Required)

Every module below operates directly on the guitar audio signal on **Core 1** with zero heap allocation:

### A. Zero-Latency Analog Guitar-Synth Core (Polyphonic & Expressive)
1. **Input Conditioning (`p4_guitar_pre_t`):**
   - `60 Hz` 2nd-order HPF (removes handling thumps & hum before envelope tracking).
   - Hysteresis **Noise Gate** (prevents single-coil hum from triggering synth filters when not playing).
   - **Sustain Compressor** (fast attack, smooth release) — critical for guitar synth pedals so notes hold steady synth-like envelopes instead of decaying too fast.
2. **Envelope Follower (`p4_env_follower_t`):**
   - Dual-speed RMS/peak detector (`attack 1–80 ms`, `release 15–600 ms`, sensitivity + polarity invert).
   - Drives resonant filter cutoff, wavefolder depth, PWM width, or reverse-swell ("Slow Gear" bowed-string synth pad) directly from pick dynamics.
3. **Analog Sub-Octave Divider (`p4_sub_divider_t`):**
   - Band-limited input LPF (`~350 Hz`) → Schmitt-trigger zero-crossing detector → T-flip-flop `/2` (`-1 octave`) and `/4` (`-2 octaves`) square/triangle waves, amplitude-modulated by the dry guitar's envelope follower.
   - Tracks single notes and power chords instantaneously (`< 1 cycle`, zero MIDI lag) for massive Moog/OC-2 bass synth weight.
4. **Wavefolder & Dynamic PWM Synth Shaper (`p4_wavefolder_t`):**
   - Transforms smooth guitar sine/fundamental harmonics into **Prophet/Juno saw, pulse-width-modulated square, and Buchla folded-sine** timbres while keeping 100% of string bends, vibrato, and polyphonic chords intact.
5. **Envelope-Driven ZDF Resonant Filter:**
   - Reuses Layer 1's existing zero-delay-feedback ladder / SVF filter (`LP12 / LP24 / BP / HP`), modulated by `env_follower + LFO + P4-One Fader 2 (Cutoff)`.
6. **Audio-Rate Ring Modulator & FM:**
   - Multiplies dry/shaped guitar by an internal sine/tri/saw carrier (`20 Hz – 4 kHz`, optionally LFO-modulated) for glassy synth bells, tremolo-at-audio-rate, and sci-fi lead textures.

### B. Polyphonic Spectral & Granular Synth Layers (Using Existing Layer 1 + PSRAM)
7. **Guitar-Driven Spectral Vocoder / Formant Bank:**
   - Uses a 12-to-16-band bandpass analysis bank on the dry guitar to extract its live harmonic envelope and impose it onto an internal **Layer 1 Supersaw / Wavetable chord or drone** — turns any strummed guitar chord into a lush polyphonic synth pad with zero pitch-tracking glitches.
8. **Granular Freeze & Synth Cloud (reusing `p4_granular`):**
   - Continuously records dry guitar into a `4–8 s` PSRAM ring buffer. Holding a P4-One touch button (or USB-MIDI sustain pedal) **freezes** the chord into an infinite evolving synth pad while you solo over it.
9. **Octave Shimmer & Poly-Harmony (reusing `p4_pitch_shift` + `p4_fx`):**
   - Parallel `+1 oct` and `+5th` pitch-shifted voices routed into the resonant synth filter and Layer 1 stereo chorus/reverb.

---

## 4. Proposed Layer 1 SDK Integration Plan

All additions are **100% backwards-compatible** — existing synths require zero changes.

### 1. Shared USB Host Arbitration (`sdk/layer1/midi/p4_usb_midi.c` + `sdk/layer1/audio/p4_usb_audio_host.c`)
Currently `p4_usb_midi.c` calls `usb_host_install()` directly. Extracting a tiny shared initializer `p4_usb_host_ensure_installed()` lets **both** `p4_usb_midi` and `p4_usb_audio_host` register as independent USB Host clients on the same OTG bus (even simultaneously through a passive USB hub).

### 2. New Header: `sdk/layer1/include/p4synth/p4_usb_audio_host.h`
```c
typedef struct {
    uint32_t sample_rate;        /* Default 48000 Hz */
    uint8_t  channels;           /* 1 (mono guitar) or 2 (stereo) */
    uint8_t  bit_depth;          /* 16 or 24 */
    bool     enable_usb_out;     /* Optional: also stream wet+dry out over USB ISO OUT */
    uint16_t jitter_frames;      /* Target ring fill (default 128 frames = 2.67 ms) */
} p4_usb_audio_host_config_t;

esp_err_t p4_usb_audio_host_start(const p4_usb_audio_host_config_t *cfg);
void      p4_usb_audio_host_stop(void);
bool      p4_usb_audio_host_is_connected(void);

/* Core 1 hard-RT pull (drift-compensated Hermite ASRC -> 16-byte aligned float32 [-1..+1]) */
uint32_t  p4_usb_audio_host_read(float *left, float *right, size_t num_frames);
```

### 3. Unified Audio Input Routing in `p4_audio.h`
Add an optional `audio_in_source` field to `p4_audio_config_t` (zero-default = `P4_AUDIO_IN_ES8311` for 100% backwards compatibility):
```c
typedef enum {
    P4_AUDIO_IN_ES8311 = 0,      /* Onboard ES8311 ADC (existing behavior) */
    P4_AUDIO_IN_USB_UAC,         /* USB Audio Class 1.0 Host interface */
    P4_AUDIO_IN_AUTO,            /* Prefer USB UAC when plugged in, else ES8311 */
} p4_audio_in_source_t;
```
Any firmware simply reads `p4_audio_in_left()` / `p4_audio_in_right()` inside its Core 1 `render_cb` — Layer 1 handles USB hot-plug, ring buffering, and drift compensation transparently.

### 4. New DSP Module: `sdk/layer1/include/p4synth/p4_guitar_synth.h`
Reusable, zero-malloc, Core 1 safe DSP primitives:
- `p4_guitar_pre_t` — HPF + noise gate + sustain compressor
- `p4_env_follower_t` — dual-speed RMS/peak envelope tracker
- `p4_sub_divider_t` — `-1 oct` & `-2 oct` analog-style frequency divider
- `p4_wavefolder_t` — wavefolder + dynamic PWM/saw shaper
- `p4_ringmod_t` — stereo audio-rate ring modulator / FM carrier
- `p4_guitar_synth_t` — all-in-one stereo guitar-synth voice with parallel `Dry / Sub / Shaper / Ring / Filter / FX` mix

### 5. Reference Example Firmware: `examples/p4-guitarsynth`
Maps directly onto the **P4-One** physical hardware:
- **Fader 1 (`GPIO 21`)**: Master Dry / Synth Wet Crossfade
- **Fader 2 (`GPIO 22`)**: Resonant Synth Filter Cutoff
- **10 × EC11 Encoders**: Gate, Sustain Comp, Sub-1, Sub-2, Wavefold/PWM, Env Depth, Resonance, RingMod Freq, Granular Freeze/Cloud, Stereo FX Mix
- **7" Touchscreen**: Live input level meter + oscilloscope (dry vs. synth overlay), 8 instant synth-guitar presets (*Mono Bass Synth*, *Poly Juno Pad*, *Buchla Fold Lead*, *Auto-Wah Funk*, *Bowed Swell Cloud*, *Octave Shimmer*, *RingMod Bell*, *Freeze Drone*), and USB interface status badge.

---

## 5. Phased Implementation Roadmap

1. **Phase 1 — USB Audio Class 1.0 Host (`p4_usb_audio_host.c`):**
   - Extract shared `p4_usb_host_ensure_installed()` so USB-MIDI and USB-Audio coexist.
   - Implement UAC 1.0 descriptor parser + ISO IN streaming + hot-plug recovery (`48 kHz` 16-bit mono/stereo).
   - Add PI-controlled Hermite drift resampler feeding `p4_audio_in_left/right()`.
   - Bench-verify clean dry guitar pass-through with `< 8 ms` latency and zero clicks over 30 min.
2. **Phase 2 — Layer 1 Guitar-Synth DSP (`p4_guitar_synth.c` + unit tests):**
   - Implement `p4_guitar_pre`, `p4_env_follower`, `p4_sub_divider`, `p4_wavefolder`, `p4_ringmod`.
   - Add host-native unit tests in `tests/layer1/test_guitar_synth.c` (sine/chirp frequency-division verification, envelope tracking latency, zero-NaN/denormal stability).
3. **Phase 3 — `examples/p4-guitarsynth` App & P4-One Panel Mapping:**
   - Build the full 7" touchscreen UI + P4-One fader/encoder bindings + 8 guitar-synth presets + optional USB ISO OUT loopback mode.
