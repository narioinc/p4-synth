# P4-ORION — Vintage 8-Voice Wide-Stereo Analog Synthesizer

**P4-ORION** (`examples/p4-orion`) is an 8-voice wide-stereo polyphonic analog synthesizer modeled around dual CEM3340-style VCOs, per-voice stereo pan spread, thermal drift, and a switchable 2-pole / 4-pole resonant VCF.

## Highlights
- **8-Voice Wide-Stereo Engine**: Dual PolyBLEP VCOs (`OSC 1` + `OSC 2` + Detune + Hard Sync) with per-voice analog pan spread (`-0.8 .. +0.8`) and VCO/VCF thermal drift.
- **Switchable 12 dB / 24 dB Filter**: Toggle between 2-pole SEM-style and 4-pole Curtis-style resonant low-pass character.
- **Unison Mode & 8 Factory Patches**: Fat unison detune leads, wide stereo strings, and brass patches with dual ADSR envelopes and vibrato/PWM LFO.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-orion
```

## Documentation
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Layer 1 DSP & Synthesis Engine SDK](https://narioinc.github.io/p4-synth/layer1/dsp-and-synth)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
