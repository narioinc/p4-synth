# P4-STRATA — Live USB Audio Guitar Synthesizer & Backing Drum Workstation

**P4-STRATA** (`examples/p4-guitarsynth`) turns the Waveshare ESP32-P4 into a low-latency (`~11–12 ms`) **live guitar synthesizer & multi-FX workstation** over USB Audio Class 1.0/2.0 Host (`p4_usb_audio_host.h`) — no MIDI pickup, no pitch-to-MIDI glitches, and no PC required.

## Highlights
- **56 Guitar-Synth Engines across 7 Banks**: `ANALOG`, `FILTER`, `PITCH`, `MOD/FX`, `CHIP`, `AMBIENT`, and `INDUST` with 4 per-engine touch rotary knobs, low-string anti-buzz conditioning, and gate-aware Auto-Makeup AGC.
- **Always-On Studio Space & Freeze**: Stereo Tape Delay, 4×4 Hadamard FDN Reverb, and global stereo **`FREEZE`** drone hold.
- **16-Voice × 16-Step Backing Drum Machine**: Dedicated `DRUMS` tab with 7 genre-matched kits and `SYNC KIT` mode.
- **8-Slot microSD Rig Save/Load**: Instant recall (`R1..R8`) on the `SPACE` tab saving full synth + FX + drum rigs to `/sdcard/projects/strata_rig_<1..8>.p4patch`.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-guitarsynth
```

## Documentation
- **[P4-STRATA User & Engine Guide](https://narioinc.github.io/p4-synth/synths/p4-guitarsynth)**
- **[USB Audio Class Host & Guitar DSP SDK Reference](https://narioinc.github.io/p4-synth/layer1/usb-audio-guitar)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
