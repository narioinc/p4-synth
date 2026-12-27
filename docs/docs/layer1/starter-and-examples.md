---
sidebar_position: 13
title: Starter CLI & Reference Synths
---

# Starter CLI (`p4-new`) & Reference Synths

Building a brand-new ESP32-P4 synthesizer on the Layer 1 SDK takes one command.

---

## 1. Scaffold a New Synth Project (`tools/p4-new/p4_new.py`)

```bash
python3 tools/p4-new/p4_new.py my-cool-synth
```

This creates `examples/my-cool-synth/` pre-configured with:
- `CMakeLists.txt` linking `sdk/layer1`
- 3-slot 16 MB `partitions.csv` + `sdkconfig.defaults` (32 MB PSRAM + 400 MHz CPU)
- `main/main.c` with Core 1 ESP-DSP polyphonic audio, USB-MIDI host, Web UI knobs/sliders, `p4_touch` XY filter pad, 240×240 Virtual Display, and Multi-Slot OTA (`p4_ota`) ready out of the box!

Build and flash wirelessly into Slot 2 (`ota_2`) without unplugging anything:

```bash
cd examples/my-cool-synth
idf.py -DIDF_TARGET=esp32p4 build
curl -X POST --data-binary @build/my_cool_synth.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"
```

---

## 2. Included Reference Synths (`examples/`)

### Flagship Default: `P4-NOVA` (`examples/p4-nova/` & `firmware/p4-base/`)
The flagship 8-track / 128-voice groovebox & microSD workstation that ships as the default firmware with P4-1 Synth (`Bank A`: `VA-Poly`, `4-Op FM`, `PSRAM WAV Sampler`, `8-voice Hybrid Drums`; `Bank B`: `Acid-303`, `Pluck-KS`, `Chord-PD`, `Perc-FM`; 16-step Sequencer + Euclidean `GEN` + `ARP`, Direct-to-SD Stereo Tape Recorder, 6-page native `1280×720` HD touch UI). See the full [P4-NOVA Guide](../p4-nova/overview).

### Reference Synth: `P4-Granular` (`examples/p4-granular/`)

A complete, self-contained **PSRAM 16-Grain Cloud & Ambient Pad Synthesizer** built directly on Layer 1:
- **32 MB PSRAM Grain Buffer**: Automatically loads the first WAV file in `/samples/` on your microSD card (or synthesizes a lush 4-second harmonic chord pad if no SD card is inserted).
- **16 Simultaneous Hann-Windowed Stereo Grains**: Real-time `Pos`, `Size`, `Density`, `Spray`, `Pitch` (-12..+12 st), `Cutoff`, `Reverb`, and `HOLD` switch.
- **Interactive Touch XY Grain Scrubber (`p4_touch`)**: Drag across the 240×240 waveform visualizer in the browser (or on an attached Waveshare DSI touch screen) to scrub grain position (`X`) and density (`Y`) in real time; tap the header to toggle `HOLD`.
- **Polyphonic Pitch Tracking**: Play any note on your Akai MPK Mini Mk4 or WebMIDI controller to transpose the grain cloud live.

### Reference Synth: `P4-FM8` (`examples/p4-fm8/`)
A **6-voice × 8-operator (48-operator) polyphonic DX/FM synthesizer** showcasing ESP32-P4 floating-point headroom:
- **4 Classic FM Topologies**: Dual 4-Op Stack (EPiano/Bell), 3-Mod + Parallel Pad, Deep 8-Op Serial Chain, and Additive 8-Harmonic Organ.
- **Interactive 240×240 Operator View + Touch XY Pad**: Tap the header to cycle FM algorithms; drag across the screen to sweep Modulation Index (`X`) and Operator Feedback (`Y`).

---

## 3. Automated GitHub Releases (`.github/workflows/release.yml`)

Tagging any release (`git tag v1.0.0 && git push --tags`) automatically builds and publishes:
- `p4-nova-esp32p4.bin` (Default 4-track Layer 1 groovebox)
- `p4-granular-esp32p4.bin` (PSRAM 16-grain ambient cloud synth)
- `p4-synth-esp32c6.bin` (ESP32-C6 Wi-Fi 6 + Web UI Studio)
- `SHA256SUMS.txt`
