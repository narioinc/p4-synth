# P4-FM8 — 6-Voice × 8-Operator (48-Op) Polyphonic DX/FM Synthesizer

**P4-FM8** (`examples/p4-fm8`) showcases the 400 MHz ESP32-P4's single-precision FPU headroom by running **48 simultaneous sine phase-modulation operators** (6 polyphonic voices × 8 operators per voice) at **48 kHz / 1.33 ms DMA** with zero xruns.

## Highlights
- **8-Operator FM Architecture**: 4 selectable routing topologies with per-operator ratio, level, envelope, and self-feedback.
- **Interactive Operator Diagram & Touch XY Pad**: Live visual algorithm block diagram plus Touch XY Modulation-Index & Feedback performance pad.
- **USB-MIDI & Web UI Ready**: Full polyphonic MIDI keyboard support alongside real-time Web UI controls.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-fm8
```

## Documentation
- **[P4-FM8 User Guide](https://narioinc.github.io/p4-synth/synths/p4-fm8)**
- **[Layer 1 Granular, FM, Additive & SF2 SDK](https://narioinc.github.io/p4-synth/layer1/granular-fm-additive-sf2)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
