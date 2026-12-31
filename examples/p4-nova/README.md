# P4-NOVA — Flagship Default Layer 1 Synth

**P4-NOVA** is the flagship multi-track groovebox & microSD workstation that ships as the default firmware with the **P4-1 Synth SDK** (`firmware/p4-base`).

This `examples/p4-nova/` project shares the exact same source files as `firmware/p4-base/main` so it can be built, forked, and packaged into the `synths-v*` microSD release bundle alongside the other Layer 1 examples.

## Highlights
- **Multi-Engine Architecture**: `VA-Poly` (PolyBLEP + Chamberlin SVF), `FM-4Op`, PSRAM WAV Sampler (`/sdcard/samples`), Hybrid Drums (`/sdcard/drums`), plus extended groovebox voices.
- **Sequencer & Performance**: 16-step per-track sequencer, Euclidean `GEN`, `ARP`, Swing, Live `REC`, and Direct-to-SD 48 kHz Stereo Tape Recorder (`TAPE SD`).
- **Master Stereo FX**: PSRAM Ping-Pong Delay + Stereo Reverb.
- **Native 7" DSI Touch UI + Web UI**: Interactive touch workflow, P4-One hardware panel controls, and 31 real-time parameters.

## Build & Flash

```bash
# Build as the flagship default via root build script
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# Or build & upload to microSD via sync_synths.py
python3 scripts/sync_synths.py p4-nova
```

## Documentation
- **[P4-NOVA Architecture & User Guide](https://narioinc.github.io/p4-synth/p4-nova/overview)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
