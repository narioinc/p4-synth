---
sidebar_position: 1
title: Default Synths Overview
---

# Default & Reference Synths (`examples/`)

Every synthesizer under [`examples/`](https://github.com/narioinc/p4-synth/tree/main/examples) is a complete, standalone **Layer 1 SDK** firmware ready to compile and flash into any of the **3 OTA slots** (`ota_0`, `ota_1`, `ota_2`) on your Waveshare ESP32-P4-WIFI6-DEV-KIT.

| Synth | Folder | Role | Synthesis Engine | Highlights |
| :--- | :--- | :--- | :--- | :--- |
| **[P4-NOVA](../p4-nova/overview)** | `examples/p4-nova/` (`firmware/p4-base/`) | **Flagship Default** | 4-Track Groovebox (VA-Poly, 4-Op FM, PSRAM Sampler, 8-Voice Drums) | 16-step Sequencer, Euclidean `GEN`, `ARP`, Direct-to-SD Stereo Tape Recorder, 5-page Touch UI, 31 controls |
| **[P4-Granular](./p4-granular)** | `examples/p4-granular/` | Reference Synth | 16-Grain Hann-Windowed Stereo PSRAM Cloud | Auto-loads microSD `/sdcard/samples` WAV, Touch XY grain scrubber, stereo feedback reverb, `HOLD` drone |
| **[P4-FM8](./p4-fm8)** | `examples/p4-fm8/` | Reference Synth | 6-Voice × 8-Operator (48-Op) Polyphonic DX/FM | 4 classic FM topologies, 240×240 operator diagram, Touch XY Mod-Index & Feedback pad |
| **[P4-STUDIO](./p4-studio)** | `examples/p4-studio/` | Advanced DSP Showcase | Wavetable + Karplus-Strong + 16-Mode Modal + 16-Band Vocoder | Full FX Rack (Moog/Chorus/Tape/FDN/Comp), Mod Matrix + MPE, PSRAM Looper, 64-Band PIE FFT Spectrum |

---

## Multi-Slot Coexistence (Zero USB Cable Needed)

Because the 16 MB SPI Flash is partitioned into **3 × 3 MB OTA slots**, you can keep all three synths installed simultaneously and flip between them from `http://p4-synth.local` → **Synths** → **Boot** (the browser automatically refreshes into the new synth once reboot completes):

```bash
# Slot 0 (Flagship Default): P4-NOVA
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# Slot 1 (Wireless OTA): P4-FM8
curl -X POST --data-binary @dist/p4-fm8.bin "http://p4-synth.local/api/ota/p4?slot=1&boot=0"

# Slot 2 (Wireless OTA): P4-Granular
curl -X POST --data-binary @dist/p4-granular.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=0"
```

Want to build your own synth to join `examples/`? Run:
```bash
python3 tools/p4-new/p4_new.py my-new-synth
```
