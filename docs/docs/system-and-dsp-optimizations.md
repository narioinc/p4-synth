---
id: system-and-dsp-optimizations
title: DSP, Synth, MIDI & System Performance Optimization Guide
sidebar_label: System & DSP Optimizations
---

# DSP, Synth, MIDI & System Performance Optimization Guide

This engineering guide documents the full set of architectural, mathematical, and hardware-accelerated optimizations available across the **P4-1 Synth** stack—spanning **Core 1 DSP & synthesis**, **MIDI & hardware control latency**, **ESP32-P4 ↔ ESP32-C6 SDIO / Wi-Fi / Ethernet connectivity**, **hardware 2D graphics (PPA) & touch**, and **SDMMC / Layer 2 FM-1 flash storage**.

> **Note:** For the already-implemented double-buffered virtual display RLE pipeline, `CTRL_BATCH (0x0F)` binary knob sync, and initial Core 1 I2S DMA / Moog / Padé `fast_tanhf` crackle fixes, see [Virtual Display & Realtime Knob Sync Optimizations](./display-and-knob-sync-optimizations.md).

---

## Executive Summary & Quantified Impact Matrix

| Subsystem | Current Bottleneck | Target Optimization | Expected Gain |
| :--- | :--- | :--- | :--- |
| **FM & Drum Oscillators** (`nova_engine.c`, `p4-fm8`) | Up to 1.15M Flash-resident `libm` `sinf()` calls/s on Core 1 | 1024-entry `DRAM_ATTR` linear-interpolated sine LUT + `uint32_t` phase accumulator | **~3× lower Core 1 CPU** (`18% → ~6%`), zero XIP cache stalls |
| **Poly Voices & Vocoder** (`p4_dsp_poly.c`, `p4_spectral.c`) | Scalar per-voice / per-band C loops (`1.53M` SVF evals/s in 16-band vocoder) | **ESP32-P4 128-bit PIE SIMD** (`4× float32`) with Structure-of-Arrays (SoA) voice/band layout | **3.2× – 3.8× DSP throughput**, unlocks 16–24 voice polyphony |
| **Wavetable & Nonlinear DSP** (`p4_wavetable.c`, `p4_fx.c`) | Single 2048-sample frame aliases above C5; hard-sync wrap & high-drive aliasing | 8-octave band-limited IFFT mipmaps + SyncBLEP + 2× polyphase half-band oversampling | **Alias-free HF (> 60 dB suppression)** at near-zero extra CPU |
| **Partitioned Convolver** (`p4_convolver.c`) | Mono-collapsed complex FFT on real signals; uniform 64-sample PSRAM CMAC | Real-packed **true-stereo single-FFT** (`L + jR`) + PIE SIMD CMAC + Non-Uniform Partitioning (NUPC) | **2× stereo efficiency**, expands IR tails from `~100 ms` to **4–8 s** |
| **PSRAM Sampler** (`p4_sampler.c`) | 16-bit WAVs expanded to `float32` in PSRAM (`2×` RAM/bus cost); 2-pt linear interp | Native `int16_t` / 4-bit IMA-ADPCM in PSRAM + 4-pt Hermite interp + SD disk-streaming tails | **50%–87% less PSRAM**, studio HF clarity, **unlimited** multisample size |
| **MIDI Timing Precision** (`p4_usb_midi.c`, `p4_audio.c`) | `ev.sample_offset = 0` quantizes notes to 64-frame (`1.33 ms`) block edges | Cycle-accurate `sample_offset ∈ [0..63]` timestamping + sub-block event slicing in `render_cb` | Note-on jitter drops from `1.33 ms` to **`< 21 µs` (1 sample)** |
| **USB-MIDI Host Hub** (`p4_usb_midi.c`) | Single `s_dev_hdl` slot despite onboard Rev 1.2 CH334 4-port USB hub | 4-device hub table (`P4_USB_MIDI_MAX_DEVS = 4`) + dedicated async SysEx/LED TX worker | Simultaneous **keyboard + pad/fader controllers** |
| **Wireless MIDI & Web** (`c6-radio`, `p4_net_midi.c`) | `p4_net_midi.c` parsers exist on P4, but C6 lacks BLE-MIDI GATT / UDP sockets; Wi-Fi modem sleep | Enable C6 **NimBLE BLE-MIDI 5.3** + UDP RTP-MIDI/OSC + `WIFI_PS_NONE` + `TCP_NODELAY` | Wireless BLE/OSC latency drops from `30–100 ms` to **`< 3 ms`** |
| **Wireless P4 OTA** (`c6-radio`, `p4_sdio_link.c`) | 10 MHz SDIO + stop-and-wait 2 KB chunks (`~65 s` for 1.2 MB FM-1 binary) | **40 MHz 4-bit SDIO** + 16 KB chunks + sliding-window pipelined flash writer task | 1.2 MB wireless P4 OTA drops from `~65 s` to **`< 4 s`** |
| **7" DSI Graphics** (`p4_display_sinks.c`, `nova_ui.c`) | Software CPU 90° transpose / 3× FM-1 scale + full-widget redraws every frame | **ESP32-P4 Hardware PPA (`esp_driver_ppa`)** SRM rotate/scale & fill + retained dirty-widget UI | **~0% Core 0 blit CPU**, tear-free 60 Hz UI |
| **Layer 2 FM-1 Flash** (`fm1_virt.c`) | Synchronous `esp_partition_erase_range` / `write` during FM-1 patch saves | Debounced background dirty-sector writeback task (500 ms coalescing window) | **Zero XIP execution stalls**, **100× less SPI flash wear** |

---

## 1. Audio Engine & DSP Synthesis Optimizations (Core 1)

### 1.1 ESP32-P4 128-Bit PIE SIMD Vectorization & SoA Voice Layouts
ESP32-P4 features **PIE (Processor Instruction Extensions)** with eight 128-bit vector registers (`q0..q7`) capable of executing **4× `float32` or 8× `int16` fused multiply-accumulates per clock cycle** at 400 MHz.
- **Current state:** `p4_audio.c` allocates 16-byte aligned `s_left` / `s_right` buffers in HP L2 SRAM, and `p4_dsp_poly.c` / `p4_convolver.c` call `esp-dsp` for biquads and FFTs, but voice oscillators, ADSR envelopes, SVF filters (`nova_engine.c`), and the 16-band vocoder (`p4_spectral.c`) still iterate over Array-of-Structures (`AoS`) voice structs one scalar float at a time.
- **Optimization:**
  - Refactor voice banks (`VA_VOICES = 8`, `FM_VOICES = 8`, `P4_VOCODER_BANDS = 16`) into **4-lane Structure-of-Arrays (`SoA`) blocks**:
    ```c
    typedef struct __attribute__((aligned(16))) {
        float ph1[4], ph2[4], dphi1[4], dphi2[4];
        float svf_lp[4], svf_bp[4], svf_f[4], svf_q[4];
        float env[4], vel[4];
    } p4_va_quad_voice_t;
    ```
  - Step **4 voices or 4 vocoder bands simultaneously** in a single vector pass. In `p4_vocoder_process_block()`, vectorizing the 16 modulator + 16 carrier SVF bandpass filters across four 4-lane SIMD passes cuts vocoder CPU load by **~3.6×**.
  - Vectorize final block mixing, master gain ramping, DC blocking, and `float32 → int32` I2S interleaving in `p4_audio.c`.

### 1.2 Eliminating Remaining Flash `libm` Calls in 48 kHz Inner Loops
Calling standard C library (`newlib`/`libm`) transcendental functions inside the Core 1 audio callback executes multi-branch IEEE-754 routines stored in XIP SPI Flash—risking instruction-cache misses whenever Core 0 accesses SPI Flash (NVS, SPIFFS, OTA, or Layer 2 `fm1_stor`).
- **Hot spots identified in current code:**
  - `firmware/p4-base/main/nova_engine.c`: 4-operator FM track calls `sinf(TWO_PI * ph)` 4× per voice × 6 voices (**1,152,000 calls/s**), analog drum synthesizer calls `sinf()`, and ping-pong delay feedback calls `tanhf()`.
  - `sdk/layer1/dsp/p4_wavetable.c`: `P4_WT_WARP_FOLD` calls `sinf()` per sample.
  - `sdk/layer1/dsp/p4_spectral.c`: `p4_vocoder_process_block()` calls `tanhf()` per sample; `p4_spectrum_compute()` calls `sqrtf()` 128× and `log10f()` 64× per frame.
- **Optimization:**
  - Provide a central SDK header `p4synth/p4_fastmath.h` with `IRAM_ATTR` inline primitives and a shared 4 KB `DRAM_ATTR` `s_sin_lut[1025]` table in internal HP L2 SRAM:
    - **32-bit fixed-point phase (`uint32_t ph32`) + 10-bit LUT + 22-bit fractional linear interpolation**: branchless wrap-around (`ph32 += dphi32`), `< -96 dB` THD, **~6× faster** than `sinf()`.
    - **`p4_fast_tanhf(x)`**: Padé `[3/2]` rational saturator (already proven in `p4_audio.c` and `p4_fx.c`) applied uniformly to `nova_engine.c` delay/bus drive and `p4_vocoder_process_block()`.
    - **Fast dB magnitude in `p4_spectrum_compute()`**: Use the identity `20 * log10(sqrt(R^2 + I^2)) = 10 * log10(R^2 + I^2)` plus IEEE-754 exponent extraction `p4_fast_log2f()` to eliminate all 128 `sqrtf()` and 64 `log10f()` calls on Core 0.

### 1.3 Anti-Aliasing & Sound Quality: Wavetable Mipmaps, SyncBLEP & 2× Oversampling
- **Band-Limited Wavetable Mipmaps (`p4_wavetable.c`)**:
  - Currently `p4_wt_bank_init_builtin()` synthesizes up to 28 harmonics into a single `2048`-sample frame. Above MIDI note `F5 (~698 Hz)`, upper harmonics exceed the 24 kHz Nyquist limit and alias back into the audible spectrum.
  - Pre-filtering each wavetable frame into **8 octave mipmap levels** at load time (zeroing FFT bins above `N / 2^oct` and running `fft_inverse`) lets `p4_wt_osc_process()` select the exact alias-free mipmap from `dphi` via `__builtin_clz()` at **zero extra runtime cost** (or crossfade adjacent octaves for seamless pitch bends).
- **Hard-Sync Anti-Aliasing (`P4_WT_WARP_SYNC`)**:
  - Add 2-point **PolyBLEP discontinuity correction** scaled by the master-wrap residual fractional phase when slave phase resets.
- **2× Polyphase Half-Band Oversampling for Nonlinear Stages (`p4_fx.c`, `nova_engine.c`)**:
  - High-drive wavefolding (`P4_WT_WARP_FOLD`), high-resonance Moog 4-pole ladder self-oscillation (`p4_moog_process_block`), and aggressive FM/bus saturation generate odd harmonics (`3f, 5f, 7f`) that fold back across 24 kHz.
  - Adding a lightweight **4-coefficient polyphase allpass half-band 2× upsampler/downsampler** (~12 multiply-adds per sample, `IRAM_ATTR`) around high-gain nonlinear blocks provides studio-grade analog warmth without harsh digital foldback.

### 1.4 True-Stereo Real-Packed & Non-Uniform Partitioned Convolution (`p4_convolver.c`)
- **2-for-1 True Stereo FFT Trick**:
  - Currently `p4_convolver_process_block()` mixes stereo down to mono (`0.5f * (L + R)`), sets all imaginary inputs to `0.0f`, runs a 128-point complex FFT, and writes identical wet signal to L and R.
  - Packing `fft_work[i*2] = L[i]` and `fft_work[i*2 + 1] = R[i]` transforms **both stereo channels simultaneously in a single complex FFT/IFFT**, delivering **true stereo impulse response convolution at 0% extra FFT cost**!
- **Non-Uniform Partitioned Convolution (NUPC)**:
  - Uniform 64-sample partitions require `N_parts` PSRAM CMAC passes every `1.33 ms`, capping practical IR lengths to ~16–32 partitions (`~40 ms`).
  - Splitting the IR into a **zero-latency head** (`4 × 64` samples in internal L2 SRAM on Core 1) + **medium/tail partitions** (`4 × 256` + `16 × 1024` samples computed asynchronously on a high-priority worker task) unlocks **2 to 8 second true-stereo acoustic hall and spring IRs** under 8% CPU!

### 1.5 Compact `int16` / ADPCM PSRAM Storage, Hermite Interpolation & Disk Streaming (`p4_sampler.c`)
- **50% PSRAM Bandwidth & Footprint Reduction**:
  - `load_single_wav_psram()` currently expands 16-bit WAV files into 32-bit `float` arrays in PSRAM (`2×` memory size and `2×` PSRAM cache-miss fill traffic per active voice). Keeping PCM as `int16_t` in PSRAM and converting the 4 neighborhood samples to float on the fly cuts PSRAM footprint and bus traffic in **half**, doubling maximum sample duration from 12 s to **24+ s per zone** (or **96+ s** with 4-bit IMA-ADPCM).
- **4-Point Hermite Cubic Interpolation**:
  - Replacing 2-point linear interpolation (`s0 + frac * (s1 - s0)`) with 4-point Catmull-Rom / Hermite interpolation eliminates dull HF roll-off when pitching samples down and metallic imaging noise when pitching up by > 5 semitones.
- **Direct-from-SD Disk Streaming**:
  - Pre-caching only the first **32 KB (`~340 ms`) attack head** of each WAV zone in PSRAM while streaming active voice sustain tails into double-buffered 16 KB ringbuffers from 4-bit 40 MHz SDMMC on Core 0 enables **multi-hundred-megabyte multisampled instruments** with instant `0 ms` note-on trigger response and `< 100 ms` patch load times.

### 1.6 Control-Rate Decimation, Linear Parameter Ramping & Micro-Crossfade Voice Stealing
- **Per-Block Linear Parameter Ramping**:
  - Currently control changes update `tc->cutoff`, `tc->reso`, `tc->volume`, or `delay_mix` instantaneously at block boundaries (750 Hz), which can cause subtle zipper steps on fast resonant sweeps. Computing `float d_param = (target - current) * inv_frames` once per 64-sample block smooths every parameter at audio rate for 1 addition per sample.
- **2 ms Micro-Crossfade Voice Stealing**:
  - When all polyphonic voices are active at full sustain and a new chord arrives, stealing the oldest voice can still produce a faint discontinuity if its waveform amplitude is non-zero. Rendering the dying voice's final `64–96` samples (`1.3–2.0 ms`) with a fast linear fade-out into a tiny scratch buffer while starting the new voice cleanly at phase `0` guarantees **100% click-free voice stealing under extreme polyphony**.

### 1.7 Memory Hierarchy Pinning (`768 KB` HP L2 SRAM vs 200 MHz Hex-PSRAM)
- ESP32-P4's 200 MHz Hex-PSRAM shares the MSPI/AXI interconnect with **MIPI-DSI DPI scanout** (`1280×720×2 @ 60 Hz ≈ 110 MB/s` continuous read bandwidth!) and Core 0 UI rendering.
- **Rule for Core 1 DSP**: Keep **all** voice structs, SVF/biquad state, wavetable active frames, sine/window LUTs, and convolver head partitions in internal `DRAM_ATTR` HP L2 SRAM, and mark Core 1 inner DSP loops `IRAM_ATTR`. Only large delay lines (`> 32 KB`), long reverb tails, and multi-second sample buffers should reside in PSRAM.

---

## 2. MIDI Pipeline & Expressive Control Optimizations

### 2.1 Sub-Millisecond Sample-Accurate Event Timestamping (`< 21 µs` Jitter)
- **Current state:** `p4_event_t` in `p4_ringbuf.h` already includes `uint16_t sample_offset`, **but** `p4_usb_midi.c`, `p4_uart_midi.c`, `p4_net_midi.c`, and `p4_sdio_link.c` leave `sample_offset = 0`, and synth `render_cb` callbacks apply all queued events at sample `0` of the 64-frame block (`±1.33 ms` timing jitter).
- **Optimization:**
  1. Record `atomic_uint_fast64_t s_block_start_us` at the top of each `audio_core1_task()` iteration.
  2. When a MIDI packet arrives on Core 0, compute:
     ```c
     uint32_t dt_us = (uint32_t)(esp_timer_get_time() - s_block_start_us);
     ev.sample_offset = (uint16_t)MIN((dt_us * s_sr) / 1000000u, s_block_frames - 1u);
     ```
  3. Add an SDK helper `p4_audio_render_sliced()` that automatically splits the `64`-frame buffer into sub-spans `[cur_frame .. ev->sample_offset]` between events—giving **every** Layer 1 synth sample-accurate (`20.8 µs` @ 48 kHz) drum/arp/MIDI timing!

### 2.2 Multi-Device USB-MIDI Host Hub Support (`P4_USB_MIDI_MAX_DEVS = 4`)
- **Current state:** The Waveshare ESP32-P4-WIFI6-DEV-KIT Rev 1.2 includes an onboard **CH334 4-port USB 2.0 Hub** (and the `P4-One` console exposes dual USB-A ports), yet `p4_usb_midi.c` stores a single global `s_dev_hdl`, `s_in_xfer`, and `s_out_xfer`—ignoring a second controller if one is already plugged in.
- **Optimization:**
  - Replace single globals in `p4_usb_midi.c` with a `usb_midi_dev_t s_devs[4]` slot table, each with its own bulk-IN transfer, bulk-OUT ringbuffer, and matched `p4_midi_surface` profile pointer (`vid`, `pid`).
  - Musicians can simultaneously connect an **Akai MPK Mini Mk4** keyboard + a **Korg nanoKONTROL2 / Novation Launchpad** with independent RGB pad feedback on each device.

### 2.3 `O(1)` Control & MIDI CC Lookup Tables + 14-Bit CC / NRPN
- **Current state:** `find_slot(uint16_t id)` in `p4_controls.c` scans `s_slots[0..s_count-1]` linearly on every `p4_ctrl_get_value()`, `p4_ctrl_set_value()`, `p4_ctrl_set_led()`, and incoming MIDI CC (`p4_controls_handle_midi_cc()`).
- **Optimization:**
  - Maintain a direct `int16_t s_id_lut[512]` fast-path table (covering all IDs `0..511` in 1 KB RAM, with fallback hash for `>= 512`) and an `int16_t s_cc_lut[128]` array populated at `p4_ctrl_register()` time—turning all control reads, writes, and CC dispatches into single-cycle **`O(1)`** lookups.
  - Add optional **14-bit MIDI CC (`CC 0..31` MSB + `CC 32..63` LSB)** pairing in `p4_controls_handle_midi_cc()` for `16,384`-step (`0.006%`) filter cutoff sweeps.

### 2.4 Activating Wireless BLE-MIDI 5.3, UDP RTP-MIDI & UDP OSC on ESP32-C6
- **Current state:** `sdk/layer1/net/p4_net_midi.c` already implements `p4_net_midi_parse_ble()`, `p4_net_midi_parse_rtp()`, and `p4_net_midi_parse_osc()`, **but** `firmware/c6-radio/main/main.c` only runs Wi-Fi HTTP/WebSocket and has BLE disabled!
- **Optimization:**
  - Enable **NimBLE Peripheral GATT MIDI Service** (`UUID 03B80E5A-EDE8-4B33-A751-6CE34EC4C700`, `7.5 ms` BLE 5.3 connection interval) on the onboard ESP32-C6 and forward raw BLE-MIDI packets over SDIO via a new `P4_LINK_MSG_NET_MIDI` frame—allowing wireless BLE-MIDI keyboards, iPads, and macOS/iOS DAWs to connect with zero dongles.
  - Open lightweight **UDP port `9000` (OSC / TouchOSC)** and **UDP port `5004` (AppleMIDI / RTP-MIDI)** sockets on C6 to forward low-latency (`< 2 ms` jitter, zero TCP head-of-line blocking) network MIDI & OSC packets straight into `p4_net_midi.c`.

### 2.5 Interrupt-Driven Dual `MCP23017` Driver & Continuous DMA ADC (`P4-One` Hardware Console)
- For the physical **P4-One enclosure** (10× EC11 encoders + 10× push switches on 2× DFRobot Gravity `MCP23017` boards + 2× 92 mm slide potentiometers):
  - Add a first-class `P4_HW_MCP23017_ENC` / `P4_HW_MCP23017_BTN` driver to `p4_controls.c` using the MCP23017 **`INTA/INTB` interrupt-on-change pins** routed to an ESP32-P4 GPIO ISR, reading `INTCAPA/B` (`16-bit` burst read @ 400 kHz I2C) **only when an encoder detents or switch clicks** (zero idle I2C bus polling!).
  - Replace `adc_oneshot_read()` polling with **`adc_continuous` DMA + hardware IIR filter** + dynamic deadband hysteresis for ultra-stable, zero-jitter 92 mm fader tracking.

---

## 3. Connectivity, SDIO Transport, Wi-Fi / Ethernet & Fast OTA

### 3.1 40 MHz High-Speed SDIO + Pipelined Sliding-Window Wireless P4 OTA
- **Current state:**
  - `p4_sdio_link.c` configures the 4-bit SDIO link between ESP32-P4 (`GPIO 14–19`) and ESP32-C6 at **`10 MHz`**.
  - `ota_p4_post_handler()` in `firmware/c6-radio/main/main.c` streams P4 `.bin` files in **2 KB stop-and-wait** chunks (`p4_ota_send_and_wait`: send 2 KB → wait for P4 flash write → wait for SDIO ACK → repeat `600×` for a 1.2 MB FM-1 binary, taking `~60–65 s`).
- **Optimization:**
  1. Raise 4-bit SDIO clock from `10 MHz` to **`25–40 MHz` High-Speed mode** (short onboard PCB traces on Waveshare Dev-Kit easily support 40 MHz = `20 MB/s` raw bus rate).
  2. Increase OTA transfer block size from `2 KB` to **`16 KB`** and decouple `esp_ota_write()` on P4 into a **64 KB PSRAM ring-buffered flash-writer task** with a **4-packet sliding-window ACK**—overlapping HTTP TCP receive on C6, SDIO DMA transfer, and P4 SPI flash programming.
  3. **Result:** Wireless OTA of a `1.2 MB` firmware (`JIANT` / `Skiff`) drops from **`~65 seconds` to `< 4 seconds`**.

### 3.2 ESP32-C6 Wi-Fi Low-Latency Tuning (`WIFI_PS_NONE` + `TCP_NODELAY`)
- **Current state:** ESP-IDF defaults ESP32-C6 Wi-Fi STA to `WIFI_PS_MIN_MODEM` (sleeping the radio between AP DTIM beacons every `100 ms`), and HTTP/WebSocket sockets leave TCP Nagle buffering enabled.
- **Optimization:**
  - Dynamically call `esp_wifi_set_ps(WIFI_PS_NONE)` whenever `ws_active_client_count() > 0` or an RTP-MIDI/OSC session is active (reverting to `WIFI_PS_MIN_MODEM` when idle to run cool).
  - Set `setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one))` alongside `SO_SNDTIMEO` on every WebSocket client socket in `c6-radio/main/main.c`.
  - **Result:** Eliminates periodic `40–100 ms` Wi-Fi latency spikes on WebUI virtual piano keys and live knob sweeps, holding roundtrip latency steady at **`2–4 ms`**.

### 3.3 Binary Upstream WebSocket Protocol & Pre-Gzipped `webui_bundle.html.gz`
- **Downstream (`P4 → C6 → Browser`)** already uses compact binary `0x0F` (`CTRL_BATCH`) and `0x01` (`FB_RECT`), **but upstream (`Browser → C6 → P4`)** still sends JSON strings (`{"type":"set","id":332,"value":0.58}`) parsed via `strstr`/`atoi`/`atof` on C6.
  - Adding an 8-byte binary upstream WebSocket opcode (`[0x11, u8 src, u16 id, f32 val]` for controls and `[0x12, u8 ch, u8 note, u8 vel, u8 on]` for MIDI notes) eliminates JSON string allocation in the browser and C string parsing on C6.
- **Pre-Gzipped Single-File WebUI (`scripts/build.py`)**:
  - Compressing `webui_bundle.html` (`~31 KB`) at build time with `gzip -9` (`~8.5 KB`) and serving it from C6 flash with `Content-Encoding: gzip` makes `http://p4-synth.local` load **3.5× faster** even over weak Wi-Fi signals while freeing `~22 KB` in C6 flash.

### 3.4 Direct 100 Mbps Wired Ethernet RMII (`IP101GRI` PHY on ESP32-P4)
- The Waveshare ESP32-P4-WIFI6-DEV-KIT includes an onboard **100 Mbps RJ45 Ethernet jack + `IP101GRI` RMII PHY** wired directly to the ESP32-P4 EMAC (and exposed on the rear cutout of the `P4-One` enclosure!).
- Adding an optional Layer 1 `p4_eth_link` module (`esp_eth_mac_new_esp32` + `esp_eth_phy_new_ip101` + mDNS `p4-synth-eth.local`) provides **zero-packet-loss `< 0.4 ms` RTP-MIDI / OSC / WebUI** and **`< 1.5 second` wired OTA** directly into ESP32-P4 without crossing Wi-Fi or SDIO.

---

## 4. Hardware 2D Graphics (PPA / DMA2D), Display & Touch Precision

### 4.1 Hardware Pixel-Processing Accelerator (`esp_driver_ppa`) Offload
- **Current state:** `waveshare_7dsi_flush_rect()` in `sdk/layer1/display/p4_display_sinks.c` performs the `1280×720 → 720×1280` 90° transpose (and `240×240 → 720×720` 3× upscale for FM-1) in C on Core 0 CPU, and `p4_gfx_fill_rect()` fills PSRAM via CPU loops.
- **Optimization:**
  - ESP32-P4 includes dedicated **PPA (Pixel-Processing Accelerator)** silicon (`#include "driver/ppa.h"`):
    - **PPA-SRM (Scale-Rotate-Mirror)**: Performs **hardware 90° / 270° rotation + arbitrary/3× scaling + RGB565↔RGB888 conversion** directly between PSRAM buffers via dedicated AXI burst DMA!
    - **PPA-Fill**: Fills large `1280×720` background rectangles in hardware at peak PSRAM memory bandwidth (`> 300 MB/s`).
  - Offloading `waveshare_7dsi_flush_rect()` and large `p4_gfx_fill_rect()` calls (`w * h >= 2048`) to PPA reduces Core 0 display blit CPU usage to **near 0%** and eliminates cache pollution.

### 4.2 VSYNC Tear-Free Double Buffering & Retained Dirty-Widget UI Rendering
- **Retained Dirty-Widget State (`nova_ui.c`)**:
  - Cache the previous frame's rendered state (`prev_snap`) so `nova_ui_render()` only redraws **widgets whose values actually changed** (e.g., only the 1 slider being dragged, or only the active playhead step + previous playhead step on `SEQ`, rather than all 64 step pads and all 4 sliders every `33 ms`).
  - Cuts per-frame PSRAM write traffic by **80%–95%** on `SYNTH`, `FX`, `SEQ`, and `SET` pages—freeing PSRAM bus headroom for MIPI-DSI scanout and multi-voice PSRAM delay/sampler reads.
- **MIPI-DSI VSYNC Sync / Dual DPI Framebuffers**:
  - Synchronizing `waveshare_7dsi_flush_rect()` commits with `on_vsync` (`esp_lcd_dpi_panel_register_event_callbacks`) prevents horizontal scanline tearing during fast full-screen oscilloscope or page transitions.

### 4.3 Interrupt-Driven / Adaptive GT9271 Touch & 1-Euro Slider Filtering
- **Adaptive / GPIO-IRQ Touch Polling (`p4_display_sinks.c`)**:
  - Currently `gt9x_touch_poll()` polls I2C0 (`0x5D` reg `0x814E`) every `16 ms` (`62.5 Hz`) continuously—even when nobody is touching the screen.
  - Switching to **adaptive polling**: `45 ms` (`22 Hz`) while idle (`s_gt_cached_count == 0`) and boosting to **`8 ms` (`125 Hz`)** the instant a finger touches down cuts idle I2C0 traffic by **65%** while cutting active slider drag latency in **half (`16 ms → 8 ms`)**!
- **1-Euro Adaptive Low-Pass Filter on Touch Coordinates (`p4_touch.c`)**:
  - Capacitive panels exhibit `±1–2 px` resting capacitance jitter when a finger holds still on a high-precision slider (like BPM or Filter Cutoff), while simple fixed smoothing adds lag during fast sweeps.
  - A 6-line **1-Euro filter** (high smoothing when finger velocity `|dx / dt|` is near zero; zero lag when moving fast) makes fine `1%` slider adjustments rock-solid while keeping rapid Kaoss XY sweeps instantaneous.

---

## 5. Storage, SDMMC & Layer 2 FM-1 Runtime Optimizations

### 5.1 Asynchronous Debounced `fm1_stor` Writeback (`sdk/layer2-fm1/core/fm1_virt.c`)
- **Current state:** `fm1_virt_flash_erase_sector()` and `fm1_virt_flash_program()` immediately invoke `esp_partition_erase_range()` (`~35–60 ms` per 4 KB sector!) and `esp_partition_write()` synchronously on the P4's main 16 MB SPI Flash. During SPI flash erase/write, ESP-IDF suspends XIP cache access on non-IRAM tasks and wears flash sectors if an FM-1 synth rewrites settings frequently.
- **Optimization:**
  - Maintain a **256-bit dirty-sector bitmap** (`256 × 4 KB = 1 MB`) in `fm1_virt.c`.
  - Reads and writes execute instantaneously (`< 1 µs`) against the `s_flash` PSRAM mirror, setting `dirty_sector_bitmap[addr >> 12] = 1` and resetting a `500 ms` quiet-time debounce timer.
  - A low-priority Core 0 background task flushes only sectors whose PSRAM contents actually differ from SPI flash (`memcmp` check before erase!) once editing settles—delivering **zero UI/XIP stalls** and **up to 100× lower flash wear**.

### 5.2 40 MHz 4-Bit SDMMC & Aligned Multi-Sector I/O (`p4_sdcard.c`)
- Configure SDMMC Slot 0 (`GPIO 39–44`) at **`SDMMC_FREQ_HIGHSPEED` (`40 MHz`)** with `max_freq_khz = 40000` and internal-DMA-capable 32 KB `setvbuf()` / multi-sector reads in `p4_sd_scan_wav_dir()` and `p4_sampler.c` (`fread` currently reads tiny `256–512` sample chunks), speeding up boot-time SD sample bank loading by **4×–6×** (`3.0 s → ~0.5 s`).

---

## Prioritized Implementation Roadmap

1. **Phase P0 — Immediate High-ROI Wins (Low Complexity, Massive Impact)**
   - `p4_fastmath.h` (`DRAM_ATTR` 1024-entry sine LUT + `IRAM_ATTR` fast math) wired into `nova_engine.c`, `p4_wavetable.c`, and `p4_spectral.c` (**3× Core 1 DSP speedup**).
   - `WIFI_PS_NONE` (when WS client active) + `TCP_NODELAY` + pre-gzipped `webui_bundle.html.gz` on `c6-radio` (**eliminates 100 ms Wi-Fi jitter & 3.5× faster page load**).
   - Adaptive `8 ms / 125 Hz` active touch polling + 1-Euro coordinate filter + retained dirty-widget UI redraws (**silky 125 Hz touch & 85% less PSRAM UI bus traffic**).
   - Debounced async `fm1_stor` dirty-sector writeback in `fm1_virt.c`.
2. **Phase P1 — Expressive MIDI & Fast Wireless OTA**
   - Sub-block `sample_offset` timestamping & `p4_audio_render_sliced()` (`< 21 µs` MIDI jitter).
   - `O(1)` control/CC lookup LUTs in `p4_controls.c` + 4-device USB-MIDI hub support in `p4_usb_midi.c`.
   - 40 MHz SDIO + 16 KB sliding-window pipelined P4 wireless OTA (`1.2 MB` in `< 4 s`).
3. **Phase P2 — Silicon Hardware Acceleration & Wireless Studio Protocols**
   - ESP32-P4 **PPA (`esp_driver_ppa`)** hardware 90° rotation, 3× FM-1 scaling, and rectangle fill offload.
   - ESP32-P4 **128-bit PIE SIMD** 4-lane SoA voice & 16-band vocoder kernels.
   - ESP32-C6 **BLE-MIDI 5.3 GATT** + **UDP RTP-MIDI / OSC** bridge into `p4_net_midi.c`.
   - Interrupt-driven dual `MCP23017` encoder/button driver + continuous DMA ADC for the `P4-One` hardware console.
4. **Phase P3 — Pro Studio DSP & Wired Ethernet**
   - 8-octave band-limited wavetable mipmaps + 2× polyphase oversampling + 2 ms crossfade voice stealing.
   - Real-packed true-stereo NUPC convolution reverb (4–8 s IRs) + `int16` Hermite disk-streaming multisampler.
   - Direct 100 Mbps RMII Ethernet (`IP101GRI`) studio transport on ESP32-P4.
