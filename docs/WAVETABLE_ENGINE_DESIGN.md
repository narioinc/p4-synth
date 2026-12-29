# P4-Synth Advanced Wavetable Synthesis & Wave Editor — Engineering Design Specification

## 1. Overview & Objectives

This document specifies the architecture, DSP mathematics, musical guardrails, hardware optimizations, and UI widget kit for **Phase 2+ Wavetable Synthesis** in the **P4-Synth Layer 1 SDK** (`sdk/layer1/`).

Goals:
1. **Parametric / Fixed Wave Sections**: Compose single-cycle `2048`-sample waveforms from `1..16` ordered piecewise sections (rational tension curves, $C^1/C^2$ smoothsteps, skewed cosines, resonant formant sine-lobes, micro-slewed pulses, Fritsch-Carlson monotone cubic splines) plus 12 built-in section presets.
2. **Hand-Drawn Freehand Waveforms & FFT Harmonic Painting**: Direct touch/mouse waveform sketching and `H1..H64` additive magnitude + phase bar painting with bidirectional `2048`-pt real FFT $\leftrightarrow$ IFFT synchronization.
3. **6-Stage Mathematical & Musical Guardrails**: Eliminate clicks, wrap-around discontinuities, touch-jitter hiss, Gibbs ringing, DC bias, phase-cancellation morph dips, and loudness jumps automatically (`SILKY`, `CRISP`, `CHIP`, `CUSTOM`).
4. **Click-Free Live Editing**: Double-buffered PSRAM mipmap pyramids (`Slot A / Slot B`) with atomic generation swap on Core 0 and 64-sample (`1.33 ms`) linear crossfade on Core 1 — zero audio clicks even while continuously drawing over held chords.
5. **10 Phase & Amplitude Warp Modes + 7× Stereo Unison + Sub Oscillator**: Windowed Hard-Sync, Bipolar Asym/Pinch Bend, Mirror, PWM, Flip, 2× Oversampled Wavefold, Through-Zero Audio-Rate PM/FM, and Amplitude Quantize, plus cache-coherent stereo unison and phase-locked sub-oscillator.
6. **Reusable RGB565 UI Widget Kit (`p4_wt_ui.h`)**: Isometric 2.5D/3D Cascade Viewer (1D horizon occlusion buffer), Dual-Mode Freehand & Wave-Section Canvas, FFT Harmonic/Phase Editor, Live Pre/Post-Warp Scope, and Keyframe Filmstrip.
7. **Example Synths**: Upgrade `examples/p4-studio` in-place and introduce flagship dual-oscillator wavetable workstation **`P4-PRISM`** (`examples/p4-prism`), both compiling natively for **ESP32-P4 (ESP-IDF v6.1.1)** and **Emscripten WASM**.

---

## 2. ESP32-P4 Hardware Optimization Architecture

Target hardware: **ESP32-P4** (400 MHz Dual-Core RISC-V `RV32IMAFC` + 128-bit PIE SIMD `Xespv`, `32 KB` L1 D-Cache with `64-byte` cache lines, `768 KB` internal HP L2 SRAM, `32 MB` 200 MHz DDR PSRAM, `16 MB` QIO Flash).

| Optimization | Mechanism | Measurable Benefit |
| :--- | :--- | :--- |
| **Block-Hoisted Frame & Mip Pointers** | Resolve `mip0/mip1/mfrac` and `f0/f1/ffrac` once per 64-sample DMA block for all `1..7` unison lanes | All unison lanes share the same two `2049`-float frames (`16.4 KB`), fitting 100% in the `32 KB` L1 D-Cache after sample 0 |
| **`2049`-Float Guard-Sample Stride (`64 B` aligned)** | Store `P4_WT_FRAME_STRIDE = 2064` (`2048` + `1` sentinel `frame[2048] = frame[0]` + 15 pad floats = `129 × 64 B` cache lines) | Eliminates `(i0 + 1) & 2047` wrap mask in the inner loop and aligns every frame start to a `64 B` L1 cache line |
| **`Q0.32` Fixed-Point Phase Accumulators** | `uint32_t ph32 += dphi32`; index = `ph32 >> 21`, frac = `(ph32 & 0x1FFFFFU) * 2^-21` | Branchless modulo-1 wrap in hardware ALU (0 branch mispredicts) |
| **Zero-`libm` `IRAM_ATTR` Core 1 Inner Loop** | Use `p4_fastmath.h` (`p4_fast_sin_turns`, `p4_fast_exp2f`, `p4_fast_tanhf`, rational warps) | Eliminates SPI-Flash XIP I-cache stalls inside 48 kHz audio callback |
| **4-Lane SoA Unison Accumulation** | `16-byte` aligned `u_ph[8]`, `u_inc[8]`, `u_pan_l[8]`, `u_pan_r[8]` unrolled in 4-lane passes | Hides RV32F FMA (`fmadd.s`) latency and maximizes dual-issue throughput |
| **$N/2$ Packed Real-FFT Baker** | Pack `2048` real samples into `1024` complex pairs (`dsps_fft2r_fc32(..., 1024)`) + unpack pass | Halves Core 0 FFT/IFFT runtime (`< 0.9 ms` for all 8 mip octaves) and halves SRAM scratch (`8 KB`) |
| **1D Horizon Occlusion Buffer in 3D UI** | Front-to-back projection maintaining `int16_t y_min[W]` in stack SRAM + direct `p4_display_fb()` writes | Every screen pixel touched at most once; single `mark_dirty` per widget |
| **Double-Buffered PSRAM Pyramids** | `slot[0]` & `slot[1]` (`2 × 1.0 MB` for 16 frames × 8 mips) + atomic `active_slot` & `edit_gen` | Zero mutexes on Core 1; `64`-sample (`1.33 ms`) linear crossfade eliminates live-drawing clicks |

---

## 3. Mathematical Specification

### 3.1 Parametric Wave Sections (`p4_wt_section_t`)
A frame is partitioned into $M \in [1, 16]$ contiguous phase segments $[x_k, x_{k+1}]$ with $x_0 = 0, x_M = 1$, endpoint values $y_{k,0}, y_{k,1} \in [-1, +1]$, and tension $\tau_k \in [-1, +1]$. For local coordinate $t = \frac{\phi - x_k}{x_{k+1} - x_k} \in [0, 1]$:

- **Rational Tension (`P4_WT_SEC_TENSION`)**: Let $\kappa = 0.92 \tau_k$ (if $\tau_k \ge 0$) or $\kappa = 3.5 \tau_k$ (if $\tau_k < 0$). Then $g(t) = \frac{(1 - \kappa)t}{1 - \kappa t}$ maps $[0,1]\to[0,1]$ smoothly with concave/linear/convex curvature and zero `expf` calls.
- **Smoothstep / Quintic (`P4_WT_SEC_SMOOTHSTEP`)**: $g(t) = 3t^2 - 2t^3$ ($\tau \le 0$) or $g(t) = 6t^5 - 15t^4 + 10t^3$ ($\tau > 0$).
- **Skewed Half-Cosine (`P4_WT_SEC_COSINE`)**: $g(t) = \frac{1}{2}(1 - \cos(\pi t^\gamma))$, $\gamma = 2^{\tau}$.
- **Windowed Formant Sine-Lobe (`P4_WT_SEC_SINE_LOBE`)**: $y(t) = \operatorname{lerp}(y_0, y_1, t) + A \sin(2\pi k t)\sin(\pi t)$, $k \in [1..8]$.
- **Micro-Slewed Pulse / Step (`P4_WT_SEC_PULSE_STEP`)**: Duty $d = 0.5 + 0.45\tau$, smooth raised-cosine step over width $\epsilon = 0.02$.
- **Tri-Peak (`P4_WT_SEC_TRI_PEAK`)**: Skewed triangle peaking at $t_p = 0.5 + 0.45\tau$.
- **Monotone Cubic (`P4_WT_SEC_MONOTONE_CUBIC`)**: Fritsch-Carlson Monotone Cubic Hermite spline across section nodes:
  - $\delta_k = \frac{y_{k+1} - y_k}{x_{k+1} - x_k}$; $m_k = 0$ if $\delta_{k-1}\delta_k \le 0$; else $m_k = \frac{1}{2}(\delta_{k-1} + \delta_k)$ clamped so $\alpha_k^2 + \beta_k^2 \le 9$. Guaranteed zero overshoot outside $[-1, +1]$.

### 3.2 6-Stage Hand-Drawn Waveform Guardrails (`p4_wt_apply_guardrails`)
1. **Stroke Resampling & Grid Snap**: Monotone cubic interpolation across skipped touch columns; optional X snap (`1/8..1/32`), Y snap (`1/8..1/16`), and symmetry (`NONE`, `MIRROR_EVEN`, `INVERT_ODD`).
2. **Cyclic Seam Closure ($C^0$ + $C^1$ on $\mathbb{S}^1$)**:
   - `P4_WT_SEAM_ZERO_LOCK`: Multiplies first/last $W$ samples (`16..128`) by raised-cosine window $\frac{1}{2}(1 - \cos(\pi n / W))$, forcing $y(0) = y(2048) = 0$ and continuous derivative.
   - `P4_WT_SEAM_CYCLIC_BRIDGE`: Computes boundary mismatch $\Delta_0 = y[0] - y[2047]$ and smoothly distributes $\pm \frac{\Delta_0}{2} h(n/W)$ across $[-W, +W] \bmod 2048$ using Hermite basis $h(u) = 1 - 3u^2 + 2u^3$.
3. **Cliff Slew Limiter (Anti-Gibbs)**: Any adjacent sample step $|\Delta y| > 0.25$ is eased across $W_{\text{slew}} \in [4..24]$ samples with a local raised-cosine blend.
4. **Zero-Phase Circular Savitzky-Golay Filter**: 7-tap cubic SG kernel `[-2, 3, 6, 7, 6, 3, -2] / 21` (1–3 passes depending on `smoothness`) removes capacitive touch tremor without phase lag or peak flattening.
5. **DC Removal**: Subtracts exact mean $\mu = \frac{1}{2048}\sum x[n]$ and zeroes FFT bin `0`.
6. **Fundamental Phase Lock & RMS Normalization**:
   - Rotates FFT bins $X[k] \leftarrow X[k] e^{-i k \theta_1}$ where $\theta_1 = \operatorname{atan2}(-\operatorname{Im} X[1], \operatorname{Re} X[1])$ so all frames share fundamental phase `0` (eliminating mid-morph phase cancellation).
   - Normalizes RMS to `0.48f` (`-6.4 dBFS`) with peak ceiling `<= 0.95f` for constant perceived loudness across morphs.

### 3.3 8-Octave Bandlimited Mipmaps & Spectral Morph
- Forward `2048`-pt real FFT $\to$ 8 inverse passes with harmonic caps `K_m = {512, 256, 128, 64, 32, 16, 8, 2}` and a 12% raised-cosine shoulder $H(k) = \frac{1}{2}(1 + \cos(\pi \frac{k - 0.88 K_m}{0.12 K_m}))$ for $0.88 K_m < k \le K_m$.
- **Spectral Keyframe Morph**: Interpolates harmonic magnitudes linearly $|X_k(t)| = (1-t)|A_k| + t|B_k|$ and phases along the shortest circular arc $\theta_k(t) = \theta_{A,k} + t \cdot \operatorname{wrap}_{[-\pi,\pi]}(\theta_{B,k} - \theta_{A,k})$, then inverse-FFTs and bakes all 8 mips.

### 3.4 10 Phase & Amplitude Warp Modes (`Core 1`)
- `NONE`, `BEND` (Asym +/-), `SYNC` (Hard Sync + PolyBLEP), `FOLD` (2× oversampled sine folder), `BEND_PINCH` (Symmetric Bend +/-), `MIRROR`, `SYNC_WIN` (Half-sine windowed click-free sync), `PWM` (Variable duty + DC comp), `FLIP` (Polarity flip + PolyBLEP), `FM_PM` (Through-zero audio-rate PM), `QUANTIZE` (Stepped amplitude crush).

---

## 4. UI Widget Library (`p4_wt_ui.h`)

Zero-allocation RGB565 widgets supporting both `1280×720` HD Touch and `240×240` WebUI:
1. `p4_ui_wt_3d_view_t`: 2.5D isometric cascade (`16..32` slices) with 1D horizon occlusion, active/modulated morph slice highlight, and X/Y `Warp × Morph` drag.
2. `p4_ui_wt_wave_editor_t`: Dual-mode Freehand Pencil + Parametric Wave Sections canvas with draggable breakpoints/tension handles, grid snap, symmetry, and guardrail indicators.
3. `p4_ui_wt_harmonics_t`: Touch-paintable `H1..H32/H64` magnitude & phase bars with live IFFT sync.
4. `p4_ui_wt_warp_scope_t`: Pre-warp ghost vs live post-warp/FM cycle preview.
5. `p4_ui_wt_filmstrip_t`: Multi-frame thumbnail strip (`COPY`, `PASTE`, `PRESET`, `MORPH X-FADE / SPECTRAL`, `SD LOAD / SAVE`).

---

## 5. Example Synths

1. **`examples/p4-studio` (Upgraded)**: Upgrades `WAVETABLE` and `VOCODER` carrier to `p4_wt_editable_t` + `p4_wt_voice_t` (5× Stereo Unison, 10 Warps, Sub Osc) and adds `[3D WAVE] [DRAW/SEC] [HARMONICS] [64-FFT]` interactive tabs inside the main viewport.
2. **`examples/p4-prism` (New Flagship)**: Dedicated Dual-Oscillator Spectral & Wavetable Workstation (`OSC A` + `OSC B` + `SUB` + `NOISE`, Cross-Osc `FM B->A` & Ring Mod, up to `7×` Stereo Unison per Osc, Dual ZDF SVF + Vowel/Comb Filter, `3× ADSR` + `2× LFO` + `16-Slot Mod Matrix`, Full Stereo FX Rack, `p4_profiler.h` CPU/SRAM HUD, full-screen `OSC/3D`, `WAVE LAB`, `MOD`, `FX`, `PATCH` pages, 12 factory patches, and WASM browser preview).
