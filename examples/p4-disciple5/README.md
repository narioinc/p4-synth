# P4-DISCIPLE5 — Vintage 5-Voice Poly-Mod Analog Synthesizer

**P4-DISCIPLE5** (`examples/p4-disciple5`) is a classic 5-voice polyphonic analog synthesizer featuring a signature **Poly-Mod** cross-modulation matrix, 4-pole resonant ZDF ladder filter, and per-voice analog component drift.

## Highlights
- **5-Voice Polyphonic + Unison**: Dual PolyBLEP VCOs (`OSC A` Saw/Pulse + Hard Sync, `OSC B` Saw/Tri/Pulse + Fine) plus white noise.
- **Poly-Mod Matrix**: Route Filter Envelope and `OSC B` directly into `OSC A` Frequency or Filter Cutoff for metallic bells, sync leads, and growling brass.
- **24 dB/oct Ladder VCF & Vintage Drift**: Resonant ZDF ladder filter with analog drive, per-voice `VINTAGE` pitch/cutoff/envelope variance, and 8 factory patches.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-disciple5
```

## Documentation
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Layer 1 DSP & Synthesis Engine SDK](https://narioinc.github.io/p4-synth/layer1/dsp-and-synth)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
