# P4-PRISM — Dual Live-Editable Wavetable Workstation

**P4-PRISM** (`examples/p4-prism`) is a dual-oscillator live-editable wavetable synthesizer built on Layer 1's Wavetable v2 engine (`p4_wavetable.h`) and interactive editor UI (`p4_wt_ui.h`).

## Highlights
- **Dual Wavetable Oscillators + Sub**: `OSC A` + `OSC B` + Sub oscillator with up to **7× stereo unison detune**, cross-oscillator FM, and **10 real-time spectral/phase warps**.
- **Interactive 7" Touch Editors**: 3D isometric wavetable cascade, freehand single-cycle waveform drawing, and 64-bin FFT harmonic editor.
- **microSD Wavetable I/O**: Load custom `.wav` wavetables from `/sdcard/wavetables` and export your sculpted tables back to `.wav`.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-prism
```

## Documentation
- **[P4-PRISM User Guide](https://narioinc.github.io/p4-synth/synths/p4-prism)**
- **[Layer 1 Wavetable v2 Engine & UI Reference](https://narioinc.github.io/p4-synth/layer1/wavetable-engine-and-ui)**
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
