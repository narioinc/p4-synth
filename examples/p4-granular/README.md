# P4-GRANULAR — 16-Grain Stereo PSRAM Cloud Synthesizer

**P4-GRANULAR** (`examples/p4-granular`) is a lush stereo granular cloud synthesizer streaming directly from 32 MB PSRAM with live touch XY scrubbing.

## Highlights
- **16-Grain Hann-Windowed Engine**: Independent grain density, size, pitch, jitter, spray, and stereo spread at 48 kHz.
- **Auto-Loaded microSD Samples**: Loads `.wav` files from `/sdcard/samples/` into PSRAM alongside built-in cloud buffers.
- **Touch XY Scrubber & `HOLD` Drone**: Perform evolving ambient textures with tactile X/Y position + pitch control and stereo feedback reverb.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-granular
```

## Documentation
- **[P4-GRANULAR User Guide](https://narioinc.github.io/p4-synth/synths/p4-granular)**
- **[Layer 1 Granular, FM, Additive & SF2 SDK](https://narioinc.github.io/p4-synth/layer1/granular-fm-additive-sf2)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
