# P4-DRUMS — 16-Voice Zero-Sample Analog/FM Drum Machine

**P4-DRUMS** (`examples/p4-drums`) is a pure-DSP 16-voice synthesized drum machine with zero external sample dependencies, featuring a dedicated 16-step sequencer and bi-directional **M-VAVE SMC-PAD** RGB LED feedback.

## Highlights
- **16 Synthesized Voices**: Analog/FM kicks, snares, claps, hats, toms, cymbals, and percussion rendered in real time at 48 kHz on Core 1.
- **8 Factory Drum Kits**: Instant kit switching with per-voice tuning, decay, tone, and velocity sensitivity.
- **16-Step `SEQ` Page & SMC-PAD LEDs**: Pattern programming on the 7" touchscreen with live pad-light feedback over USB-MIDI.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-drums
```

## Documentation
- **[P4-DRUMS User Guide](https://narioinc.github.io/p4-synth/synths/p4-drums)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
