---
title: P4-STRATA (56-Engine Guitar Synth & Drum Workstation)
sidebar_position: 8
---

# P4-STRATA — 56-Engine Live Guitar Synthesizer & 16-Voice Drum Workstation

Located at `examples/p4-guitarsynth`, **P4-STRATA** turns your **P4-One / Waveshare ESP32-P4** into a studio-grade **live guitar synthesizer, multi-FX rack, and backing drum workstation**. Plug any class-compliant USB Audio interface (such as a **NUX Mighty Plug Pro** in `Dry Out` mode, **Behringer UMC**, **Focusrite Scarlett**, or **iRig HD**) straight into the ESP32-P4 USB-OTG Host port — no MIDI pickup, no pitch-to-MIDI latency, and zero PC required.

| **SYNTH Page — 56 Engines & Touch Rotary Knobs** | **DRUMS Page — 16-Voice × 16-Step Sequencer** |
| :---: | :---: |
| ![P4-STRATA Guitar Synth UI](/img/synths/p4-guitarsynth-main.png) | ![P4-STRATA 16x16 Drum Sequencer](/img/synths/p4-guitarsynth-drums.png) |

Unlike pitch-to-MIDI guitar converters that mis-track bends, vibrato, and double-stops, **P4-STRATA** processes your raw 48 kHz dry guitar waveform directly in real time on **Core 1** using waveshaping, analog-modeled sub-octave dividers, Zero-Delay Feedback (ZDF) 24 dB/oct ladder filters, dual-formant vocal banks, polyphonic pitch shifters, quadrature frequency shifters, classic 8-bit/16-bit silicon engines, and lush granular/cathedral clouds.

---

## Architecture & Signal Flow

```text
  Guitar (Hi-Z Dry Out)
        │  USB-OTG High-Speed 480 Mbps (UAC 2.0 S32_LE or UAC 1.0 S16/S24)
        ▼
  p4_usb_audio_host (Core 0 ISO IN × 4 URBs → 2048-frame Lock-Free SPSC Ring)
        │  PI-Controlled 4-Point Hermite Drift-Compensating Resampler (~4 ms)
        ▼
  Input Preamp & Conditioning (Core 1, 128-frame / 2.67 ms blocks)
   ├─ 2-Stage 75 Hz High-Pass Filter (eliminates sub-bass rumble)
   ├─ Low-String Balance Trim (-3.5 dB below 190 Hz so low E/A/D match high strings)
   ├─ Ripple-Free 2-Stage Envelope Follower (~11.5 ms, zero 164 Hz buzz on low E2)
   └─ Soft Pickup Noise Gate
        │
        ├──► Active Guitar-Synth Engine (1 of 56 across 7 Banks, 4 Touch Knobs P1..P4)
        │         └──► Gate-Aware Wet-Bus Auto-Makeup AGC (1.0× .. 3.4×)
        │
        ├──► Global Stereo FREEZE (64 KB Internal SRAM int16_t Granular Cloud)
        │
        ▼  Dry / Wet Mix
  Always-On Global SPACE Rack (SPACE Tab)
   ├─ PSRAM Stereo Studio Tape Delay (40..1200 ms, ping-pong feedback, wow/flutter)
   └─ 4×4 Hadamard FDN Cathedral Reverb (prime PSRAM delay lines, damping, size)
        │
        ├──► + 16-Voice × 16-Step Backing Drum Engine (DRUMS Tab, 7 Genre Kits)
        │
        ▼
  3-Stage Mastering Limiter (p4_compressor + C1 soft_ceiling 0.78..0.96)
        │
        ▼  I2S DMA (48 kHz Stereo) → ES8311 DAC → Headphones / Line Out / Speaker
```

---

## All 56 Studio Guitar-Synth Engines (7 Color-Coded Banks)

Every engine loads curated musical defaults for its 4 custom-labeled touch rotary knobs (`P1..P4`), dry/wet mix, Tape Delay, and FDN Reverb.

### Bank 1 — `ANALOG` (Classic Mono & Poly Analog Synths)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 0 | **LADDER SUB** | Analog `-1` / `-2` octave divider + 24 dB/oct ZDF ladder | `SUB -1`, `SUB -2`, `CUTOFF`, `RESO` |
| 1 | **POLY SAW V** | Polyphonic saw/wavefold harmonic generator + stereo ensemble | `FOLD`, `OCTAVE`, `CUTOFF`, `CHORUS` |
| 2 | **PWM ENSEMBLE** | Dynamic pulse-width modulation + 4-tap BBD chorus | `PWM`, `SWELL`, `CUTOFF`, `CHORUS` |
| 3 | **BRASS SWELL** | Bowed brass envelope swell into resonant ladder filter | `ATTACK`, `ENV MOD`, `CUTOFF`, `RESO` |
| 4 | **ACID SQUELCH** | High-resonance accent-driven acid filter synth | `ACCENT`, `DRIVE`, `CUTOFF`, `RESO` |
| 5 | **WEST FOLD LPG** | West-Coast wavefolder into vactrol-style low-pass gate | `FOLD`, `SYMM`, `LPG DEC`, `RESO` |
| 6 | **DUAL-FILT LEAD** | Cascaded resonant HPF + LPF synth lead | `HPF PK`, `LPF CUT`, `ENV AMT`, `DRIVE` |
| 7 | **DRAWBAR ORGAN** | Sub + fundamental + `+1` octave tonewheel with rotary | `SUB`, `UPPER`, `ROTARY`, `TONE` |

### Bank 2 — `FILTER` (Envelope, Formant & Sequenced Filters)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 8 | **FUNK ENV WAH** | Expressive envelope-triggered resonant LP/BP wah | `SENS`, `BASE`, `Q RESO`, `LP/BP` |
| 9 | **TALKBOX VOWEL** | Dual-formant (`F1`/`F2`) vocal vowel morph filter | `VOWEL`, `ENV SWP`, `Q BITE`, `DRIVE` |
| 10 | **STEP FILTER 8** | 8-step rhythmic tempo filter sequencer (4 patterns) | `RATE`, `DEPTH`, `RESO`, `PATT` |
| 11 | **LFO WOBBLE** | Sub synth + LFO-modulated 24 dB/oct ladder wobble | `RATE`, `DEPTH`, `SUB`, `RESO` |
| 12 | **SAMPLE & HOLD** | Stepped random sci-fi resonant filter with slew | `RATE`, `RANGE`, `RESO`, `SLEW` |
| 13 | **CHOIR FORMANT** | Bowed 3-band vocal synth choir pad | `VOWEL`, `SWELL`, `CHORUS`, `AIR` |
| 14 | **COMB SITAR** | Tuned Karplus-Strong metallic comb resonator | `PITCH`, `DECAY`, `DAMP`, `BRIGHT` |
| 15 | **PHASER SYNTH** | 6-stage all-pass phaser + resonant notch sweep | `RATE`, `DEPTH`, `FDBK`, `NOTCH` |

### Bank 3 — `PITCH` (Harmonic, Shimmer & Granular Clouds)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 16 | **ANGEL SHIMMER** | `+1` octave shimmer pitch shifter + FDN cathedral | `SHIMMER`, `FEEDBK`, `TONE`, `CHORUS` |
| 17 | **CRYSTAL FIFTHS** | Simultaneous `+5th` & `+1` octave synth harmony | `+5TH`, `+OCT`, `CUTOFF`, `CHORUS` |
| 18 | **BARITONE -12** | Polyphonic `-1` octave synth bass tracking | `OCT MIX`, `CUTOFF`, `RESO`, `DRIVE` |
| 19 | **MICROPITCH 12S** | Stereo dual micro-detune 12-string wideness | `DETUNE`, `WIDTH`, `AIR`, `CHORUS` |
| 20 | **VIOLIN SWELL** | Auto-bowed slow-attack ambient string pad | `SWELL`, `SHIMMER`, `TONE`, `CHORUS` |
| 21 | **REVERSE CLOUD** | Windowed reverse granular tail generator | `GRAIN`, `TONE`, `SHIMMER`, `FDBK` |
| 22 | **FREEZE DRONE** | Infinite chord sustain pad while soloing dry over top | `CLOUD`, `CUTOFF`, `MOD`, `SWELL` |
| 23 | **ARP PITCH STEP** | Rhythmic tempo-synced pitch-shift arpeggiator | `RATE`, `SCALE`, `CUTOFF`, `MIX` |

### Bank 4 — `MOD/FX` (Modulation, Ring, Lo-Fi & Studio Clean)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 24 | **RINGMOD BELLS** | Stereo audio-rate ring modulator with envelope FM | `FREQ`, `ENV FRQ`, `LFO`, `TONE` |
| 25 | **FREQ SHIFTER** | Barberpole quadrature Hilbert frequency shifter | `SHIFT`, `RANGE`, `FDBK`, `WIDTH` |
| 26 | **JET FLANGER TZ** | Through-zero tape jet flanger | `RATE`, `DEPTH`, `FDBK`, `TONE` |
| 27 | **ROTARY CAB** | Dual-rotor horn + drum cabinet simulation | `SPEED`, `HORN`, `DRIVE`, `DEPTH` |
| 28 | **VINYL LO-FI** | Warm mid-tread bitcrusher + tape wow/flutter radio | `BITS`, `CRUSH`, `WARP`, `BAND` |
| 29 | **PULSE 8-BIT** | Gated square pulse + 4-bit retro crunch | `CRUSH`, `SUB`, `GATE`, `TONE` |
| 30 | **STEREO CHOPPER** | Harmonic stereo pan-tremolo + filter | `RATE`, `DEPTH`, `SHAPE`, `WIDTH` |
| 31 | **STUDIO CLEAN** | Transparent opto compressor + dimension chorus + EQ | `COMP`, `CHORUS`, `TREBLE`, `BASS` |

### Bank 5 — `CHIP` (Classic Chiptune Silicon)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 32 | **PULSE 2A-03** | `12.5%` / `25%` / `50%` duty pulse + triangle sub | `DUTY`, `TRI SUB`, `CRUSH`, `TONE` |
| 33 | **POCKET DMG-01** | Stepped 4-bit wavetable + duty cycle sweep | `DUTY SW`, `4B WAVE`, `STEP`, `TONE` |
| 34 | **SILICON 6581** | PWM + saw hybrid through gritty resonant filter | `PWM`, `CUTOFF`, `GRIT Q`, `SUB` |
| 35 | **FM CHIP 2612** | 16-bit metallic 2-op FM + 9-bit DAC warmth | `FM IDX`, `RATIO`, `9B DAC`, `TONE` |
| 36 | **POLY LFSR-8** | Poly-LFSR buzz square + dual sub-octaves | `POLY NZ`, `SUB -1`, `SUB -2`, `TONE` |
| 37 | **BRR ECHO 700** | 16-bit warm BRR interpolation + stereo echo | `BRR BIT`, `WARMTH`, `CHORUS`, `SWELL` |
| 38 | **ARCADE 60HZ** | Fast 6–32 Hz chiptune chord arpeggiator | `ARP SPD`, `CHORD`, `DUTY`, `TONE` |
| 39 | **LASER LFSR-NZ** | Square lead + pick-triggered LFSR noise burst | `NOISE`, `DECAY`, `TRI SUB`, `TONE` |

### Bank 6 — `AMBIENT` (Lush & Cinematic Synths)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 40 | **EVENT HORIZON** | Deep bowed swell + warm sub pad + cathedral space | `SWELL`, `WARMTH`, `SUB PAD`, `CHORUS` |
| 41 | **ETHEREAL BLOOM** | Bowed `+5th`/`+1 Oct` harmonic mist cathedral | `BLOOM`, `SHIMMER`, `CHORUS`, `AIR` |
| 42 | **SOLAR WIND** | Ultra-slow breathing dual-filter drone | `DRIFT`, `DEPTH`, `WARMTH`, `SUB` |
| 43 | **GLASS MARIMBA** | Crystalline resonant chime + octave shimmer | `SPARKLE`, `CHIME`, `TONE`, `CHORUS` |
| 44 | **TAPE MEMORY** | Nostalgic warm wow/flutter lo-fi ambient pad | `WOW`, `WARMTH`, `SWELL`, `CHORUS` |
| 45 | **DEEP OCEAN SUB** | Velvet `-1` octave sub-bass whale pad | `SUB`, `CUTOFF`, `SWELL`, `DRIFT` |
| 46 | **CELESTIAL CHOIR** | Lush vocal formant pad + `+1` octave angel shimmer | `VOWEL`, `SWELL`, `ANGEL`, `CHORUS` |
| 47 | **CLOUD FREEZE** | Velvet granular cloud pad (pair with `FREEZE`) | `CLOUD`, `CUTOFF`, `SHIMMER`, `BREATH` |

### Bank 7 — `INDUST` (Industrial & Dark Synths)

| # | Engine | Character | Custom Touch Knobs (`P1` / `P2` / `P3` / `P4`) |
| :-: | :--- | :--- | :--- |
| 48 | **IRON SAW GRIND** | Asymmetric wavefold + sub + resonant ladder | `GRIND`, `SUB`, `CUTOFF`, `RESO` |
| 49 | **CYBERPUNK BASS** | Dark FM Reese + `-1` octave ladder wobble | `FM GRIT`, `SUB`, `WOBBLE`, `CUTOFF` |
| 50 | **METAL RING** | Harsh audio-rate ring mod + decimator bite | `RING HZ`, `CRUSH`, `BITE Q`, `DRIVE` |
| 51 | **STATIC GATE** | Gated metallic noise static + sub-octave | `STATIC`, `SUB`, `CUTOFF`, `DRIVE` |
| 52 | **DISTORTED ACID** | Overdriven wavefolder into squelchy acid ladder | `FOLD`, `ACCENT`, `CUTOFF`, `RESO` |
| 53 | **MACHINE STUTTER** | Hard-edged (`0.5 ms` ramped) chopper + bit sub | `RATE`, `CRUSH`, `SUB`, `DEPTH` |
| 54 | **SUB-ZERO DRONE** | Dark `-12` / `-2` octave sub + jet flanger | `SUB -2`, `FLANGE`, `CUTOFF`, `GRIT` |
| 55 | **GLITCH BITFOLD** | Sample-&-hold bitcrush + wavefolder + notch | `RATE`, `FOLD`, `CRUSH`, `NOTCH` |

---

## 16-Voice × 16-Step Backing Drum Sequencer (`DRUMS` Tab)

Tap **`DRUMS`** in the top bar to switch to the dedicated rhythm page while your guitar synth keeps running uninterrupted:

- **16 Procedural Zero-Sample Voices**: `KICK 1`, `KICK 2`, `SNARE`, `SNARE2`, `CLAP`, `RIM`, `CL HAT` (chokes `OP HAT`), `OP HAT`, `LO TOM`, `MD TOM`, `HI TOM`, `CRASH`, `RIDE`, `PERC 1`, `PERC 2`, `SHAKER`.
- **7 Genre-Matched Kits**: `ANALOG`, `FILTER`, `PITCH`, `MOD/FX`, `CHIP`, `AMBIENT`, `INDUST` — each with custom pitch, decay, drive, optional retro bit quantization, tone filter, and a curated 16-step starter groove.
- **`SYNC KIT` Mode**: Automatically switches the drum kit character whenever you switch guitar-synth banks.
- **Zero Idle CPU**: Inactive drum voices skip all DSP, and the sequencer takes a zero-cost fast path when stopped.

---

## Hardware Setup (USB Audio Interface)

1. Connect your USB guitar interface to the **ESP32-P4 USB-OTG Host port** (USB-A Host port on the Waveshare ESP32-P4-WIFI6-DEV-KIT).
2. **NUX Mighty Plug Pro (`1fc9:8260`)**: In the MightyAmp app, set **USB Routing → `Dry Out`** so P4-STRATA receives your pure unprocessed guitar signal at 48 kHz / 24-bit (`S32_LE`).
3. Plug headphones or studio monitors into the Waveshare board's **3.5 mm jack** (ES8311 DAC).
4. The status bar displays the connected USB device name, UAC version (`UAC2` / `UAC1`), sample format, and live input/output meters.

---

## Build, Flash & MicroSD Install

```bash
# Build & flash directly over USB
cd examples/p4-guitarsynth
idf.py -DIDF_TARGET=esp32p4 build flash

# Or upload to microSD library over Wi-Fi (no USB cable needed)
curl -X POST --data-binary @examples/p4-guitarsynth/build/p4_guitarsynth.bin \
  "http://p4-synth.local/api/sd/upload?file=p4_guitarsynth.bin"
```
