# P4-NOVA — Factory Default ESP32-P4 Firmware (`p4-base`)

**P4-NOVA** is the default factory ESP32-P4 firmware built by `scripts/build.py all` and flashed to `ota_0`. Built 100% on the **Layer 1 Native SDK (`sdk/layer1`)**, it is an 8-track / 128-voice groovebox & microSD workstation. Its `partitions.csv` and `sdkconfig.defaults` also serve as the canonical template copied by `tools/p4-new/p4_new.py`.

## Highlights
- **Multi-Engine Architecture**: `VA-Poly` (PolyBLEP + SVF), `FM-4Op`, PSRAM WAV Sampler (`/sdcard/samples`), Hybrid Drums (`/sdcard/drums`), `Acid-303`, `Pluck-KS`, `Chord-PD`, and `Perc-FM`.
- **Sequencer & Performance**: 16-step per-track sequencer, Euclidean pattern generator (`GEN`), Arpeggiator (`ARP`), Swing, Live `REC`, and **Direct-to-SD 48 kHz Stereo Tape Recorder** (`TAPE SD`).
- **6-Slot / 48-Algorithm Modular Synth FX Rack**: Live signal chain (`Filter/Pitch`, `Dynamics`, `Gain`, `Modulation`, `Delay`, `Reverb`) with 8 synth-tailored algorithms per slot and 4 hardware-aligned `ENC 1–4` macro cards.
- **Native 7" DSI Touch UI (`1280×720`) + Web UI**: Interactive 6-page touch screens, interrupt-driven dual-MCP23017 10× EC11 encoders + dual 92 mm slide faders (`Volume` + `Drive`), and real-time WebUI at `http://p4-synth.local`.

## Build & Flash

```bash
# Build and flash P4-NOVA to ESP32-P4
python3 scripts/build.py p4
python3 scripts/build.py flash-p4 --port /dev/ttyACM0
```

## Documentation
- **[P4-NOVA Architecture & User Guide](https://narioinc.github.io/p4-synth/p4-nova/overview)**
- **[Layer 1 Native SDK Reference](https://narioinc.github.io/p4-synth/layer1/overview)**
- **[Building & Flashing Guide](https://narioinc.github.io/p4-synth/building)**
