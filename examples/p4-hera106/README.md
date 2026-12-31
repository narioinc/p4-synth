# P4-HERA106 — Vintage 6-Voice DCO + BBD Chorus Synthesizer

**P4-HERA106** (`examples/p4-hera106`) is a warm, punchy 6-voice polyphonic DCO synthesizer with a 4-position static HPF, 24 dB/oct OTA-style low-pass filter, and a dual-mode stereo BBD chorus.

## Highlights
- **Single-DCO Architecture (6 Voices)**: Simultaneous mixable Saw + PWM Pulse + `-1 Oct` Square Sub-Oscillator + White Noise for instant sweet-spot programming.
- **Classic Filter Stage**: 4-position static HPF (`0` = warm bass boost, `1..3` = progressive high-pass) feeding a 24 dB/oct resonant OTA low-pass filter (`FREQ`, `RES`, `ENV`, `LFO`).
- **Stereo BBD Chorus (`OFF / I / II / I+II`)**: Iconic lush stereo chorus paired with 8 classic factory patches and a tactile vertical-fader touchscreen UI.

## Build & Upload

```bash
python3 scripts/sync_synths.py p4-hera106
```

## Documentation
- **[All Example Synths Overview](https://narioinc.github.io/p4-synth/synths/overview)**
- **[Layer 1 DSP & Synthesis Engine SDK](https://narioinc.github.io/p4-synth/layer1/dsp-and-synth)**
- **[Building & Multi-Slot OTA Guide](https://narioinc.github.io/p4-synth/synths/build-and-ota)**
