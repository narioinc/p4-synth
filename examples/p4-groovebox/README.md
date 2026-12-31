# P4-GROOVEBOX — 808/909 Drums, Multi-Zone Sampler & Euclidean Sequencer

**P4-GROOVEBOX** (`examples/p4-groovebox`) is a standalone groovebox & multi-sampled instrument workstation built on Layer 1 SDK synthesis, sequencing, microtonal tuning, convolution reverb, and direct-to-SD recording modules.

## Highlights
- **Hybrid Sound Sources**: 8-voice analog 808/909 drum machine paired with a multi-zone electric piano / `.sfz` sampler.
- **Polyrhythmic Euclidean Sequencer**: Per-track `E(k, 16)` Euclidean pattern generator with rotation, swing, and microtonal Scala tuning support.
- **Convolution Reverb & SD Tape Recorder**: Real-time IR convolution reverb and lossless 48 kHz stereo WAV recording to microSD.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-groovebox
```

## Documentation
- **[P4-GROOVEBOX User Guide](https://narioinc.github.io/p4-synth/synths/p4-groovebox)**
- **[Layer 1 Sequencer, Recorder & Network MIDI SDK](https://narioinc.github.io/p4-synth/layer1/sequencer-recorder-netmidi)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
