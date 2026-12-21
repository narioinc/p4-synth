# P4-NOVA — Flagship Default Layer 1 Synth

**P4-NOVA** is the flagship 4-track groovebox & microSD workstation that ships as the default firmware with the **P4-1 Synth SDK** (`firmware/p4-base`).

This `examples/p4-nova/` project shares the exact same source files as `firmware/p4-base/main` so you can explore, build, or fork it alongside other Layer 1 examples like [`examples/p4-granular`](../p4-granular).

## Highlights
- **4 Simultaneous Engines**: VA-Poly (PolyBLEP + Chamberlin SVF), 4-Op FM, PSRAM WAV Sampler (`/sdcard/samples`), and 8-Voice Hybrid Drums (`/sdcard/drums`).
- **Sequencer & Performance**: 16-step per-track sequencer, Euclidean `GEN`, `ARP`, Swing, Live `REC`, and Direct-to-SD 48 kHz Stereo Tape Recorder (`TAPE SD`).
- **Master Stereo FX**: PSRAM Ping-Pong Delay + Stereo Reverb.
- **5-Page 240×240 Interactive Touch UI + 31 Web/Hardware Controls** (`p4_touch` + `p4_display` + `p4_controls`).

## Build & Flash

```bash
# Option A: Build as the flagship default via root build script
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# Option B: Build directly from examples/p4-nova/
cd examples/p4-nova
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 0 (or Slot 1/2)
curl -X POST --data-binary @build/p4_nova.bin "http://p4-synth.local/api/ota/p4?slot=0&boot=1"
```
