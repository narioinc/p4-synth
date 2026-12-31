# P4-PATCH26 — 4-Voice Polyphonic Semi-Modular Patch-Cord Synthesizer

**P4-PATCH26** (`examples/p4-patch26`) is a 12-module semi-modular patch-cord synthesizer built on Layer 1's `p4_modular` DSP graph with sagging Bezier touch patch cords on the 7" DSI display.

## Highlights
- **12-Module Semi-Modular Rack (4-Voice Poly / Mono)**: `MIDI/CLK`, `VCO 1`, `VCO 2`, `NOISE/S&H`, `LFO 1`, `LFO 2`, `MIX/RM`, `VCF` (SVF LP/BP/HP), `ENV 1`, `ENV 2`, `VCA`, and `FX/OUT` (Stereo Delay + Scope).
- **Normalled Signal Flow**: Plays immediately with zero cables; patching any cord overrides the normalled connection with click-free gain ramping.
- **Touch Patching & Attenuverters**: Supports both tap-to-patch and drag-to-patch, per-cable attenuverters (`-100%..+100%`), `SOLID / GHOST / HIDE` cable modes, and 8 factory patches.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-patch26
```

## Documentation
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Layer 1 Convolver, Pitch & Modular Graph SDK](https://narioinc.github.io/p4-synth/layer1/convolver-pitch-graph)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
