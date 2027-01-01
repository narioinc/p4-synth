# P4-GRANULAR PRO — 32-Grain Polyphonic Stereo PSRAM Granular Synthesizer

**P4-GRANULAR PRO** (`examples/p4-granular`) is a flagship 6-voice polyphonic stereo granular synthesizer streaming directly from 32 MB PSRAM with a 4-page 1280×720 HD touchscreen UI, 10× EC11 encoder control, and dual 92 mm slide faders.

## Highlights
- **32-Grain / 6-Voice Polyphonic Stereo Engine**: 6 grain window shapes (`HANN`, `TUKEY`, `TRI`, `EXP`, `GAUSS`, `REV-EXP`) + continuous `WIN TILT`, 8-scale harmonic pitch quantizer + octave shimmer, micro-loop 8-slice stepper, auto-scan playhead, `HOLD` drone, and `FREEZE`.
- **8 Built-In Stereo Sources + `/sdcard/samples` WAV Library**: 8 lush stereo PSRAM beds plus up to 24 custom `.wav` files from microSD (generate & USB-upload 8 studio WAVs via `python3 scripts/gen_granular_samples.py --upload`).
- **Full Modulation & Space FX Chain**: Sub-oscillator anchor, 2 multi-wave LFOs → 7 targets, Stereo SVF (`LP`/`BP`/`HP`), Juno dual-voice stereo chorus, PSRAM ping-pong delay, and Hall / Shimmer / Cloud stereo reverb.
- **4-Page 1280×720 HD UI + P4-One Panel**: Live 256-bin waveform + 32 floating grain particles with XY scrubbing, context-aware `ENC 1–4` macro cards, always-on `ENC 5–10`, and dual faders (`Fader 1` = Volume, `Fader 2` = Grain Position).

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-granular
python3 scripts/gen_granular_samples.py --upload
```

## Documentation
- **[P4-GRANULAR PRO User Guide](https://narioinc.github.io/p4-synth/synths/p4-granular)**
- **[Layer 1 Granular, FM, Additive & SF2 SDK](https://narioinc.github.io/p4-synth/layer1/granular-fm-additive-sf2)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
