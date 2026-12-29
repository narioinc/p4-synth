---
sidebar_position: 4
title: P4-STUDIO (All-in-One Advanced DSP + MPK4)
---

# P4-STUDIO — Advanced Layer 1 DSP & Akai MPK Mini Mk4 Showcase

**Source**: [`examples/p4-studio/main/main.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-studio/main/main.c)

**P4-STUDIO** integrates **all 8 advanced Layer 1 SDK modules** simultaneously into one playable workstation on the Waveshare ESP32-P4-WIFI6-DEV-KIT:

1. **4 Switchable Sound Engines** (tap the top header, turn **Engine**, or hit **Akai Pads 1–4**):
   - **`WAVETABLE`**: 6-voice MPE 5× Stereo Unison morphing wavetable (`p4_wavetable.h` + `p4_wt_ui.h`) with 10 Warp modes (Windowed Sync, Pinch, Mirror, PWM, Flip, 2× Fold, Quantize), Sub Osc, and live click-free wave/section/harmonic editing.
   - **`KARPLUS`**: 6-voice Karplus-Strong plucked string (`p4_physmod.h`).
   - **`MODAL-16`**: 16-mode parallel resonator (`p4_physmod.h`) sweeping harmonic marimba → metallic bell.
   - **`VOCODER`**: 16-band channel vocoder (`p4_spectral.h`) driven by live ES8311 Line-In / Mic (`GPIO11`) and the upgraded unison wavetable carrier.
2. **Full Stereo FX Rack (`p4_fx.h`)**: ZDF 4-Pole Moog Ladder → 4-Tap BBD Chorus → PSRAM Tape Delay → 4×4 Hadamard FDN Reverb → Master Bus Compressor.
3. **16-Slot Modulation Matrix & MPE (`p4_modmatrix.h`)**: LFO1 + Touch X/Y routed live to Morph and Moog Cutoff.
4. **PSRAM Stereo Audio Looper (`p4_looper.h`)**: `LOOP REC`, `UNDO`, `REV` (reverse playback), and `CLEAR` with live LED feedback.
5. **Live 64-Band PIE FFT Spectrum Analyzer (`p4_spectral.h`)**: Real-time dB-scaled frequency bars on the 240×240 display.
6. **Akai MPK Mini Mk4 Surface (`p4_midi_surface.h`) + Performance Engine (`p4_midi_perf.h`)**: Full 8-knob, 8-pad RGB, Transport, Scale/Chord/Arp+Latch, 4-lane CC Automation, and 24-PPQN MIDI Clock Out sync!

---

## Akai MPK Mini Mk4 Hardware Control Map (`0x09E8:0x005D`)

| MPK Mini Mk4 Control | P4-STUDIO Action | Feedback |
| :--- | :--- | :--- |
| **Knobs K1 – K8 (`CC 70–77`)** | `Engine`, `Morph`, `Warp`, `Cutoff`, `Reso`, `Chorus`, `Tape Dly`, `FDN Rev` | Mirrors live to `http://p4-synth.local` + records into Automation when armed |
| **Pads 1 – 4 (Ch 10, `36–39`)** | Instant Engine select (`WAVETABLE`, `KARPLUS`, `MODAL-16`, `VOCODER`) | Active pad lights **Cyan** via RGB SysEx |
| **Pad 5 (Ch 10, `40`)** | Cycle **Scale Quantizer** (`Chromatic → Minor → Pent Minor → Dorian`) | Lights **Green** when active |
| **Pad 6 (Ch 10, `41`)** | Cycle **1-Finger Chord** (`Off → Minor → Min7 → Maj7`) | Lights **Violet** when active |
| **Pad 7 (Ch 10, `42`)** | Cycle **Arp + Latch** (`Off → Up+Latch → UpDown+Latch`, 2 oct) | Lights **Amber** when active |
| **Pad 8 (Ch 10, `43`)** | Toggle **Looper REC / OVERDUB / PLAY** | Lights **Red** while recording/overdubbing |
| **Transport (`CC 115–119`)** | `STOP` = Clear Loop, `REC` = Loop Rec, `QUANTIZE` = Arm CC Auto, `LOOP` = Reverse | Synced to 24-PPQN USB-MIDI Clock Out (`0xF8`) |

---

## Native 1280×720 HD Touchscreen UI (with 240×240 WebUI Fallback)

![P4-STUDIO 1280x720 HD FFT & Performance Deck](/img/synths/p4-studio-main.png)

- **Top Bar (`P4-STUDIO` • Direct 4-Engine Buttons • `REBOOT`)**: One-tap switching between `WAVETABLE`, `KARPLUS`, `MODAL-16`, and `VOCODER` plus software reboot.
- **Top-Left `746×278` Switchable Wavetable Lab & FFT Viewport (`3D WAVE` / `DRAW/SEC` / `HARMONICS` / `64-FFT`)**:
  - **`3D WAVE`**: Interactive 2.5D isometric wavetable cascade (drag `X = Warp`, `Y = Morph`) + 16-frame keyframe filmstrip + quick Warp Mode & Unison (`1..5`) pills.
  - **`DRAW/SEC`**: Live freehand finger drawing & parametric wave-section handle editor with `SILKY / CRISP / CHIP` guardrails, 12 built-in shapes, and Spectral Morph Fill.
  - **`HARMONICS`**: Touch-paintable `H1..H32` FFT harmonic magnitude & phase bars synced live via IFFT.
  - **`64-FFT`**: Real-time dB-scaled 64-band PIE FFT spectrum & XY Mod Pad (`MORPH × MOOG CUTOFF`).
- **Bottom-Left Looper & Performance Deck**: Big touch buttons for **`LP:PLAY/REC`**, **`UNDO`**, **`REV`**, **`CLEAR`**, plus **`SCALE`**, **`CHORD`**, and **`ARP`** cyclers.
- **Right 8 Touch Sliders**: Direct finger control over **`WT MORPH`**, **`WT WARP`**, **`MOOG CUTOFF`**, **`MOOG RESO`**, **`BBD CHORUS`**, **`TAPE DELAY`**, **`FDN REVERB`**, and **`MASTER VOL`**.

## Build & Flash

```bash
cd examples/p4-studio
idf.py -DIDF_TARGET=esp32p4 build

# Wireless OTA into Slot 2 (ota_2) and boot immediately
curl -X POST --data-binary @build/p4_studio.bin "http://p4-synth.local/api/ota/p4?slot=2&boot=1"
```
