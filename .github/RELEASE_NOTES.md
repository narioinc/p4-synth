Pre-built ESP32-P4 & ESP32-C6 binaries for **P4-1 Synth** (`synths-v0.5.0`).

### What's New in Specific Synths

- **MAJOR UPGRADE — `P4-Granular Pro` (`p4_granular.bin`)**: Rebuilt into a flagship **32-Grain, 6-Voice Polyphonic Stereo Granular Synthesizer**!
  - **32 simultaneous stereo grains** streaming from an 8-second stereo PSRAM buffer with **6-voice polyphonic MIDI + ADSR amp envelopes** and latching **`HOLD` Drone**.
  - **6 grain window shapes** (`HANN`, `TUKEY`, `TRI`, `EXP`, `GAUSS`, `REV-EXP`) with continuous asymmetric **`WIN TILT`** (`5%..95%`), **8-scale harmonic pitch quantizer** (`OFF`, `CHROM`, `OCT`, `5THS`, `mPENT`, `MAJOR`, `DORIAN`, `LYDIAN`), **`OCTAVE SHIMMER`**, and per-grain **`REVERSE`** probability.
  - **8 built-in stereo PSRAM sound sources** (`CELESTIAL PAD`, `GLASS BELLS`, `TAPE STRINGS`, `ANALOG BRASS`, `VOCAL CHOIR`, `CRYSTAL HARP`, `CINEMA DRONE`, `WARM RHODES`) + microSD **`/sdcard/samples/*.wav`** browser (up to 24 files), **8-slice micro-loop stepper**, auto-scan playhead, **`FREEZE`**, and one-tap **`SEED CLOUD`** musical randomizer.
  - **Full Modulation & Space FX Chain**: Sub-oscillator anchor, **2 multi-wave LFOs** (`SINE`/`TRI`/`SAW`/`S&H` → 7 targets), Stereo SVF (`LP`/`BP`/`HP`), Juno dual-voice stereo chorus, PSRAM ping-pong delay, and **Hall / Shimmer / Cloud** stereo reverb.
  - **4-Page 1280×720 HD Touchscreen UI** (`CLOUD`, `GRAIN`, `MOD`, `SRC & FX`) with live 256-bin waveform + 32 floating grain particles, XY touch scrubbing, context-aware **`ENC 1–4`** macro cards, always-on **`ENC 5–10`**, and dual 92 mm slide faders (`Fader 1` = Master Volume, `Fader 2` = Grain Position).
  - Includes **`p4-granular-samples-wav.zip`** (8 studio-grade 48 kHz seamless-loop WAV files ready for `/sdcard/samples/`).

- **UPGRADED — `P4-NOVA` (`p4-synth-esp32p4.bin`)**: **6-Slot / 48-Algorithm Modular Synth FX Rack & 10× EC11 Panel Support**!
  - New live 6-slot modular FX chain (`Filter/Pitch`, `Dynamics`, `Gain`, `Modulation`, `Delay`, `Reverb`) with **8 synth-tailored algorithms per slot (48 total)** — individually bypassable with zero idle CPU overhead.
  - Hardware-aligned **`ENC 1–4`** macro cards directly control the 4 live parameters of the selected FX slot on the `FX` page; **`ENC 5–10`** control Track, Voice, BPM, Track Volume, Delay Mix, and Reverb Mix.
  - Dual 92 mm slide faders mapped to **Master Volume (`GPIO 21`)** and **Master Drive (`GPIO 22`)** with stationary-fader anti-fight tracking.

### Layer 1 SDK & Platform Improvements (All Synths)

- **Upgraded `p4_granular.h` / `p4_granular.c`**: Bumped to **32 grains**, true stereo PSRAM buffers (`p4_granular_init_stereo`, `p4_granular_load_stereo_pcm`, `p4_granular_load_float`), 6 windows + tilt, 8-scale harmonic pitch quantizer, micro-loop, auto-scan, sound-on-sound overdub, lock-free 30 FPS visualization telemetry (`p4_granular_get_vis`), and **6-voice polyphonic MIDI wrapper** (`p4_granular_poly_t`).
- **Interrupt-Driven 10× EC11 Hardware Panel Driver (`p4_panel_hw.h`)**: Dual-MCP23017 scanner driven by `IA` interrupts (`GPIO 2`/`GPIO 3`, zero idle I²C polling), auto-probes `0x20/0x21` with automatic fallback to `0x27/0x26` (DFRobot `DFR0626`), 4-step Gray-code quadrature, and velocity acceleration.
- **11 Opt-In Peripheral Driver Utils (`sdk/utils/`)**: Standalone zero-Layer-1-overhead ESP-IDF v6.x C/C++ components for **M5Stack Tab5**, **Waveshare ESP32-P4-WIFI6-Touch-LCD-X**, and **Waveshare ESP32-P4-WIFI6-DEV-KIT** (`PI4IOE5V6408`, `BMI270`, `INA226`, `RX8130`, `ES8388`, `ES7210`, `GT9xx`, `ES8311`, `MCP23017`, `WS-DSI-BL`, and board descriptors).

---

### Downloads
- **`p4-synth-sample-synths-sdcard.zip`**: Extract into `/sdcard/firmwares/` on your microSD card (or upload via the WebUI microSD Library).
- **`p4-synth-base-and-c6-firmware.zip`**: Factory recovery images (`P4-NOVA` + `c6-radio` + bootloaders + partition tables) for flashing via **`p4-tools`**.
- **`p4-granular-samples-wav.zip`**: 8 studio-grade 48 kHz seamless-loop WAV sample beds — extract into `/sdcard/samples/` on your microSD card.
