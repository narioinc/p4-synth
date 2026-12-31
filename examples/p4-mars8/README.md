# P4-MARS8 — Vintage Dual-VCO 8-Voice Polyphonic Analog Synthesizer

**P4-MARS8** (`examples/p4-mars8`) is an 8-voice dual-VCO polyphonic analog synthesizer with cross-modulation (`X-MOD`), hard oscillator sync, switchable 12/24 dB VCF, and a native 7" touch panel + playable keyboard.

## Highlights
- **Dual PolyBLEP VCOs (8 Voices)**: `VCO-1` (Saw/Pulse/Tri) + `VCO-2` (Saw/Pulse/Sine + Detune) with `X-MOD` (`VCO-2 → VCO-1` pitch FM) and Hard Sync.
- **Dual Filter & Envelopes**: 1-pole HPF + switchable 12 dB / 24 dB resonant low-pass VCF, separate Filter (`ENV-1`) and Amp (`ENV-2`) envelopes, triangle LFO (PWM/VCF), and stereo chorus.
- **8 Factory Patches**: Classic pads, brass, strings, and sync leads ready to play via touchscreen or USB-MIDI.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-mars8
```

## Documentation
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Layer 1 DSP & Synthesis Engine SDK](https://narioinc.github.io/p4-synth/layer1/dsp-and-synth)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
