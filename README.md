<div align="center">

# 🎹 P4-1 Synth

### Build Studio-Grade Hardware Synths on a ~$30 Board — *or* Run Existing M-VAVE FM-1 Firmwares Unmodified

![P4-1 Synth Vector Poster](docs/static/img/p4-synth-poster.svg)

[![Docs](https://img.shields.io/badge/Docs-GitHub%20Pages-0ea5e9?style=for-the-badge&logo=docusaurus&logoColor=white)](https://narioinc.github.io/p4-synth/)
[![ESP-IDF](https://img.shields.io/badge/ESP--IDF-v6.1-e7352c?style=for-the-badge&logo=espressif&logoColor=white)](https://narioinc.github.io/p4-synth/building)
[![Target](https://img.shields.io/badge/Board-Waveshare%20ESP32--P4%20(~%2430)-22c55e?style=for-the-badge)](https://narioinc.github.io/p4-synth/hardware-setup)
[![Audio](https://img.shields.io/badge/Audio-48kHz%20%7C%201.33ms%20DMA-8b5cf6?style=for-the-badge)](https://narioinc.github.io/p4-synth/layer1/audio-engine)
[![Printables](https://img.shields.io/badge/3D%20Print-Printables-fa6831?style=for-the-badge&logo=printables&logoColor=white)](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35)
[![MakerWorld](https://img.shields.io/badge/3D%20Print-MakerWorld-00ae42?style=for-the-badge)](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107)

**[Read the Full SDK Docs](https://narioinc.github.io/p4-synth/)** • **[Layer 1 Native SDK](https://narioinc.github.io/p4-synth/layer1/overview)** • **[P4-NOVA Flagship Synth](https://narioinc.github.io/p4-synth/p4-nova/overview)** • **3D Enclosure ([Printables](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35) / [MakerWorld](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107))** • **[1-Command FM-1 Porter](https://narioinc.github.io/p4-synth/layer2/p4-port-cli)**

</div>

---

## 💡 Why Build on P4-1 Synth? (1/4 the Cost, 10× the Headroom)

Love hacking on portable grooveboxes like the **M-VAVE FM-1**, but tired of paying **$100–$130+**, fighting cramped RAM, or being locked into a closed JieLi toolchain?

The **Waveshare ESP32-P4-WIFI6-DEV-KIT** costs roughly **$25–$35** — **3–4× cheaper than an M-VAVE FM-1** — yet ships out of the box with a **400 MHz dual-core RISC-V CPU**, **128-bit PIE SIMD**, **32 MB PSRAM**, **ES8311 Hi-Fi Audio Codec + onboard speaker amp**, **microSD slot**, **USB-A Host for any MIDI keyboard**, and an **onboard ESP32-C6 Wi-Fi 6 chip** that turns any phone or laptop into a live wireless **Virtual Display & Control Surface** (`http://p4-synth.local`).

No soldering required to start making music. Plug in a USB-C cable and any USB-MIDI keyboard (like an **Akai MPK Mini Mk4**), open your browser, and start coding DSP in C.

### Head-to-Head: Waveshare ESP32-P4 vs. M-VAVE FM-1

| Feature | **Waveshare ESP32-P4 + P4-1 SDK** | **M-VAVE FM-1** |
| :--- | :--- | :--- |
| **Street Cost** | **~$25 – $35 USD** 🔥 | ~$100 – $130+ USD |
| **CPU & DSP** | **400 MHz Dual-Core RISC-V + 128-bit PIE SIMD** (ESP-DSP) | JieLi AC7016N (proprietary `pi32v2` toolchain) |
| **RAM for Samples & FX** | **32 MB PSRAM** + 768 KB SRAM (multi-MB WAVs, huge reverbs, tape recording) | ~640 KB SRAM (tight `.pool` budgets) |
| **Audio Latency & I/O** | **48 kHz / 64-frame DMA (`1.33 ms`)**, 3.5 mm stereo out **+ auto-switching onboard speaker** | 44.1 kHz stereo out |
| **Storage** | **16 MB Flash + microSD Card Slot** (direct-to-SD WAV recording & sample banks) | 1–4 MB SPI Flash |
| **Display & Controls** | **Wireless 240×240 Web Studio (`p4-synth.local`)** out of the box + pluggable SPI/MIPI-DSI LCD & custom GPIO knobs/faders/pads | Fixed built-in 240×240 LCD + fixed buttons |
| **USB-MIDI** | **Class-Compliant USB-MIDI 1.0 Host** (plug in any USB keyboard/controller directly) | USB-MIDI Device |
| **Toolchain** | **100% Open-Source ESP-IDF + C/C++20** | Reverse-engineered bare-metal SDK |
| **FM-1 Compatibility** | **Runs unmodified FM-1 firmwares via `p4-port`!** | Native |

---

## 🎸 New in Release `synths-v0.4.0`: Live USB Guitar Synthesizer (**P4-STRATA** & UAC 1.0/2.0 Host)

Turn your ~$30 ESP32-P4 into a **studio-grade live guitar synthesizer & multi-FX workstation** — **no MIDI pickup, no pitch-to-MIDI tracking glitches, and no PC required**:

- **Plug-and-Play USB Audio Host (`p4_usb_audio_host.h`)**: Native USB 2.0 High-Speed (`480 Mbps`) **UAC 1.0 & UAC 2.0** capture streams 48 kHz dry guitar directly from class-compliant interfaces (verified with **NUX Mighty Plug Pro** in `Dry Out` mode, Behringer UMC, Focusrite, iRig HD) through a lock-free SPSC ring and PI-controlled 4-point Hermite drift-compensating resampler (`~11–12 ms` round-trip).
- **56 Guitar-Synth Engines across 7 Banks ([P4-STRATA](https://narioinc.github.io/p4-synth/synths/p4-guitarsynth))**: `ANALOG`, `FILTER`, `PITCH`, `MOD/FX`, `CHIP`, `AMBIENT`, and `INDUST` — complete with touch rotary knobs, always-on Studio Tape Delay + 4×4 Hadamard FDN Reverb, global stereo **`FREEZE`**, low-string anti-buzz conditioning, and gate-aware Auto-Makeup AGC.
- **Built-In 16-Voice × 16-Step Backing Drum Machine**: Dedicated `DRUMS` page with 7 genre-matched kits and `SYNC KIT` mode so you can jam with full synth + beats from one box.

👉 **[Explore P4-STRATA Guitar Synth →](https://narioinc.github.io/p4-synth/synths/p4-guitarsynth)** • **[USB Audio Host & Guitar DSP SDK Guide →](https://narioinc.github.io/p4-synth/layer1/usb-audio-guitar)**

---

## 🚀 Build Your Own Synth in Minutes (Layer 1 SDK)

Stop writing boilerplate I2S DMA drivers, USB-MIDI parsers, and Wi-Fi UIs. The **Layer 1 Native SDK (`sdk/layer1`)** gives you a single-header foundation where **declaring a parameter automatically generates a real-time Web UI knob/slider/button *and* optional physical hardware binding**:

```c
#include "p4synth/p4synth.h"

/* 1. Declare controls once -> instantly live in Web UI + MIDI CC + optional GPIO/ADC */
static const p4_ctrl_desc_t my_controls[] = {
    { .id = 0, .name = "Cutoff", .group = "Filter", .type = P4_CTRL_KNOB, .midi_cc = 74, .default_val = 0.7f },
    { .id = 1, .name = "Reso",   .group = "Filter", .type = P4_CTRL_KNOB, .midi_cc = 71, .default_val = 0.2f },
    { .id = 2, .name = "Drive",  .group = "FX",     .type = P4_CTRL_SLIDER, .default_val = 0.3f },
    { .id = 3, .name = "Arp",    .group = "Perf",   .type = P4_CTRL_SWITCH, .default_val = 0.0f },
};

/* 2. Hard-real-time audio callback pinned exclusively to Core 1 (1.33 ms blocks) */
static void my_audio_cb(float *out_l, float *out_r, size_t nframes, void *ctx) {
    /* Render with ESP-DSP PIE 128-bit SIMD, PSRAM wavetables, or custom C DSP */
}

void app_main(void) {
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    cfg.synth_name = "My-P4-Synth";
    cfg.audio.enable_speaker_pa = true;   /* Built-in speaker; auto-mutes on headphones */
    p4synth_init(&cfg);
    p4_controls_register_many(my_controls, 4);
    p4_audio_start(my_audio_cb, NULL);    /* Zero xruns on Core 1 while Core 0 handles UI/SD/MIDI */
}
```

### What You Get Out of the Box in Layer 1
- **Hard-RT Core 1 Audio (`p4_audio.h`)**: 48 kHz stereo ES8311 I2S DMA with lock-free SPSC event rings (`p4_ringbuf.h`) and zero-overhead CPU/peak telemetry.
- **ESP-DSP PIE SIMD Library (`p4_dsp.h`)**: Hardware-accelerated 128-bit vector math, PolyBLEP oscillators, SVF/biquad filters, ADSR envelopes, and 8-voice polyphonic engine.
- **Unified Physical + Virtual Controls (`p4_controls.h`)**: `KNOB`, `SLIDER`, `SWITCH`, `BUTTON`, `ENCODER`, `PAD`, `LED` — build a hardware enclosure with real pots/encoders/pads later *or* control everything immediately in the browser.
- **microSD Sample Banks & Direct-to-SD Tape Recorder (`p4_sdcard.h`)**: Auto-scaffolds `/samples`, `/drums`, `/projects`, `/recordings` on FAT32 microSD; loads WAVs straight into 32 MB PSRAM and records 48 kHz stereo master stems lock-free to SD.
- **Pluggable Display Engine (`p4_display.h`)**: 240×240 RGB565 2D graphics streamed to the browser at 30 Hz via PackBits Hybrid RLE over 4-bit SDIO (31–67 ms full-screen refresh), ready for SPI/MIPI-DSI LCDs later.
- **Class-Compliant USB-MIDI 1.0 Host (`p4_usb_midi.h`)**: Hot-plug any class-compliant USB-MIDI controller on the Waveshare USB-A port (verified with **Akai MPK Mini Mk4** and **M-VAVE SMC-PAD** with RGB LED feedback).
- **USB Audio Class 1.0/2.0 Host (`p4_usb_audio_host.h`)**: Stream live 48 kHz dry guitar/instrument audio over native High-Speed USB into Core 1 DSP with automatic PI Hermite clock-drift compensation.

---

## 🎛️ Included Default Showcase: **P4-NOVA**

Flash the default firmware (`firmware/p4-base`, also available as a standalone example in [`examples/p4-nova/`](examples/p4-nova/)) and your ~$30 board immediately becomes **P4-NOVA** — a 4-track Layer 1 groovebox & workstation built entirely on `sdk/layer1`:
- **4 Simultaneous Engines**: **VA-Poly** (PolyBLEP + SVF), **4-Op FM** (multiple algorithms + feedback), **PSRAM WAV Sampler** (loads from microSD `/samples`), and **8-Voice Hybrid Drum Machine**.
- **Sequencer & Performance**: 16-step per-track sequencer, Euclidean pattern generator (`GEN`), Arpeggiator (`ARP`), Swing, Live `REC`, and **Direct-to-SD 48 kHz Stereo Tape Recorder** (`TAPE`).
- **Master Stereo FX**: PSRAM Ping-Pong Delay + Stereo Reverb.
- **5-Page Live 240×240 UI + 31 Web/Hardware Controls** at `http://p4-synth.local`.

👉 **[Explore P4-NOVA Architecture & User Guide →](https://narioinc.github.io/p4-synth/p4-nova/overview)**

### More Ready-to-Flash Example Synths (`examples/`)
Every example below is a standalone Layer 1 SDK firmware that can coexist across your board's **3 OTA slots** (`ota_0`, `ota_1`, `ota_2`):

- **[P4-STRATA](https://narioinc.github.io/p4-synth/synths/p4-guitarsynth)** ([`examples/p4-guitarsynth/`](examples/p4-guitarsynth/)) — 56-engine live USB Audio Guitar Synthesizer (7 banks: `ANALOG`, `FILTER`, `PITCH`, `MOD/FX`, `CHIP`, `AMBIENT`, `INDUST`), Studio Tape Delay + FDN Reverb, global stereo `FREEZE`, and a 16-voice × 16-step backing drum machine.
- **[P4-PRISM](https://narioinc.github.io/p4-synth/synths/p4-prism)** ([`examples/p4-prism/`](examples/p4-prism/)) — Dual live-editable wavetable workstation (`OSC A` + `OSC B` + `Sub`, up to `7×` unison) with 3D isometric cascade, freehand/FFT harmonic editors, 10 warps, cross-osc FM, and `.wav` export.
- **[P4-DRUMS](https://narioinc.github.io/p4-synth/synths/p4-drums)** ([`examples/p4-drums/`](examples/p4-drums/)) — 16-voice zero-sample analog/FM drum machine with 8 drum kit patches, dedicated 16-step `SEQ` page, velocity tracking, and M-VAVE SMC-PAD RGB LED feedback.
- **[P4-CHOP](https://narioinc.github.io/p4-synth/synths/p4-chop)** ([`examples/p4-chop/`](examples/p4-chop/)) — SP-404/MPC-style sample slicer, independent WSOLA time-stretch & pitch, touch-scrubbable waveform, stutter/tape-stop FX, live bus resampling, 4 factory loops + `/sdcard/samples/*.wav`, and optional **M-VAVE SMC-PAD** support.
- **[P4-Granular](https://narioinc.github.io/p4-synth/synths/p4-granular)** ([`examples/p4-granular/`](examples/p4-granular/)) — 16-grain Hann-windowed stereo PSRAM cloud synth with auto-loaded microSD WAVs, Touch XY grain scrubber, `HOLD` drone, and stereo feedback reverb.
- **[P4-FM8](https://narioinc.github.io/p4-synth/synths/p4-fm8)** ([`examples/p4-fm8/`](examples/p4-fm8/)) — 6-voice × 8-operator (48-Op) polyphonic DX/FM synthesizer with 4 selectable topologies, live operator block diagram, and Touch XY Mod-Index & Feedback pad.
- **[P4-STUDIO](https://narioinc.github.io/p4-synth/synths/p4-studio)** ([`examples/p4-studio/`](examples/p4-studio/)) — All-in-one DSP workstation combining Wavetable, Karplus-Strong, 16-Mode Modal, and 16-Band Vocoder engines with Moog/Chorus/Tape/FDN/Comp FX, 64-band PIE FFT spectrum, PSRAM looper, and Akai MPK Mini Mk4 integration.
- **[P4-Groovebox](https://narioinc.github.io/p4-synth/synths/p4-groovebox)** ([`examples/p4-groovebox/`](examples/p4-groovebox/)) — 8-voice analog 808/909 drum machine + multi-zone Rhodes/`.sfz` sampler, polyrhythmic Euclidean `E(k,16)` sequencer, microtonal tunings, convolution IR reverb, and direct-to-SD stereo WAV recorder.

👉 **[Browse All Synths & Screenshots →](https://narioinc.github.io/p4-synth/synths/overview)**

---

## 🔄 Bonus: Porting M-VAVE FM-1 Community Synths (`p4-port`)

Want to run existing M-VAVE FM-1 community synths on your ESP32-P4? **Layer 2 (`sdk/layer2-fm1` + `tools/p4-port/p4_port.py`)** auto-detects supported upstream HAL/BSP layouts, runs upstream asset generators out-of-tree, places large `.pool`/`.ramx` buffers into 32 MB PSRAM, and backs flash saves on a persistent 1 MB `fm1_stor` partition. Standard repos build in a single command without upstream edits, while heavily customized or non-standard firmwares may require adapter extensions or Level 3 fallback.

### Three Porting Levels

| Level | Mode / Adapters | How It Works | Best For & Trade-offs |
| :--- | :--- | :--- | :--- |
| **Level 1** | **BSP Shim** (`felucca-bsp`, `fm1-open`) | Cross-compiles bare-metal FM-1 C repos against pure-C99 `fm1_*.h` / `fm1_engine_control.h` shims with automatic `.pool`/`.ramx` PSRAM linker fragments. | Classic Felucca-based synths (**JIANT**, **Skiff**, **SLOOP 1**, **`fm1_open`**). Full native speed; repos using custom undocumented JieLi peripherals may need shim additions. |
| **Level 2** | **Portable Host** (`fm1-base`, `sloop3-hal`) | Links modern, HAL-separated FM-1 firmwares (`fm1-base` / `hal/fm1/`) directly to the Layer 1 audio, display, and control host. | Cleanly abstracted synths (**SLOOP 3**, `fm1-base` apps). Most reliable native path with minimal shim surface. |
| **Level 3** | **WAMR AOT Catch-All** (`wasm-vibe`, *experimental*) | Compiles `.wasm` simulator builds into RV32IMAFC Flash-XIP `.aot` modules via WAMR `wamrc` (opt-in via `--allow-wasm` or passing a `.wasm`/`.aot` file). | Fallback for non-standard or C-incompatible projects. Experimental; requires `wamrc` and has higher CPU overhead than native Level 1/2 builds. |

```bash
# Native Level 1 / Level 2 port (auto-detects adapter, zero upstream edits for supported layouts)
python3 tools/p4-port/p4_port.py build https://github.com/juanjiant-bit/JIANT.git --flash /dev/ttyACM0

# Experimental Level 3 WAMR AOT fallback (opt-in)
python3 tools/p4-port/p4_port.py build <repo-url-or-file.wasm> --allow-wasm --flash /dev/ttyACM0
```

### Verified Live on Waveshare Rev 1.2 Hardware (Zero Upstream Edits)

| Firmware | Layer / Adapter | Upstream Repo | Verified Live Hardware Status |
| :--- | :--- | :--- | :--- |
| **P4-NOVA** *(Default)* | **Layer 1 Native** | `firmware/p4-base` | 4-track groovebox + SD Tape Recorder, 5-page UI (67 ms), 31 controls, 0 xruns |
| **JIANT FM v10.9.28** | `felucca-bsp` | `juanjiant-bit/JIANT` | Full 240×240 screen (**31 ms**, 13.5 KB), 6-track engines, 21/21 controls, 0 xruns |
| **Skiff v2.8** | `felucca-bsp` | `illuminus5/skiff` | Full 240×240 screen (102 ms), auto PSRAM `.pool`/`.ramx`, live audio, 0 xruns |
| **SLOOP 1** | `felucca-bsp` | `isod89/sloop-fm1` | Full 240×240 screen (~76 ms, 14.7 KB), live audio, 21/21 controls, 0 xruns |
| **SLOOP 3** | `sloop3-hal` | `isod89/sloop3-fm1` | Full 240×240 screen, live groovebox audio, 21/21 controls + blinking LEDs |
| **FM-1 Open** | `fm1-open` | `m-vave/fm1_open` | Adapter integrated in `p4-port` |

---

## ⚡ 60-Second Quickstart

```bash
# 1. Clone the repo
git clone https://github.com/narioinc/p4-synth.git
cd p4-synth

# 2. Build P4-NOVA base synth, Web UI, ESP32-C6 Wi-Fi firmware, and docs
python3 scripts/build.py all

# 3. Flash ESP32-P4 over USB-C
python3 scripts/build.py flash-p4 --port /dev/ttyACM0

# 4. Provision Wi-Fi (or join SoftAP 'P4-1-Synth-Setup' at 192.168.4.1)
python3 scripts/build.py set-wifi --port /dev/ttyACM0 --ssid "YourWiFi" --pass "YourPass"

# 5. Plug in any USB-MIDI keyboard and open the Wireless Synth Studio!
open http://p4-synth.local
```

---

## 📚 Full Documentation

Every SDK module, C function signature, hardware pinout, and porting detail is documented in the live Docusaurus portal:

- **[Hardware Setup & Pinout (Waveshare Rev 1.2)](https://narioinc.github.io/p4-synth/hardware-setup)**
- **[Hardware BOM, Wiring & 3D-Printable Enclosure](https://narioinc.github.io/p4-synth/hardware/overview)** — Download ready-to-print STL/3MF files on **[Printables](https://www.printables.com/model/1983748-p4-one-the-modular-powerful-synth-based-on-the-35)** or **[MakerWorld](https://makerworld.com/en/models/3942996-p4-one-synth#profileId-4590107)**
- **[Layer 1 Native SDK Reference (10 Module Guides)](https://narioinc.github.io/p4-synth/layer1/overview)**
- **[P4-NOVA Showcase Synth Internals](https://narioinc.github.io/p4-synth/p4-nova/overview)**
- **[Layer 2 FM-1 Porting & `p4-port` CLI](https://narioinc.github.io/p4-synth/layer2/overview)**
