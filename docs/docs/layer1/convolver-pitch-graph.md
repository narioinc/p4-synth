---
sidebar_position: 12
title: Convolver, Pitch Shifter & Modular Graph
---

# FFT Convolver, Shimmer Pitch-Shifter & Audio-Rate Patchbay

**Headers**: [`p4_convolver.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_convolver.h) • [`p4_pitch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_pitch.h) • [`p4_graph.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_graph.h)

---

## 1. Partitioned PIE FFT Convolution Reverb / Cab IR (`p4_convolver.h`)

Implements **zero-latency uniform partitioned overlap-save FFT convolution** (`B = 64` frames, `N = 128`-point complex FFT via ESP-DSP PIE SIMD, up to `64` partitions = `4096` samples in PSRAM) with automatic RMS energy normalization.

```text
Overlap-Save Input:   x_blk = [prev_64 | cur_64] -> X[k] = FFT(x_blk)
Frequency Delay Line: Y[k]  = sum_{p=0}^{P-1} FDL[head - p][k] * H[p][k]
Time Output:          y[n]  = IFFT(Y)[64..127]
```

```c
bool p4_convolver_init(p4_convolver_t *c, float sample_rate);
bool p4_convolver_load_preset(p4_convolver_t *c, p4_ir_preset_t preset);
bool p4_convolver_load_ir(p4_convolver_t *c, const float *ir, size_t len);
bool p4_convolver_load_wav(p4_convolver_t *c, const char *wav_path);
void p4_convolver_set_mix(p4_convolver_t *c, float mix);
void p4_convolver_process_block(p4_convolver_t *c, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `preset` | `p4_ir_preset_t` | `P4_IR_SPRING_TANK`, `P4_IR_STUDIO_ROOM`, or `P4_IR_CAB_4X12`. |
| `ir`, `len` | `const float *`, `size_t` | Raw mono Impulse Response (up to 4096 samples), partitioned into 64-sample FFT spectra and normalized by `0.85 / sqrt(sum(ir^2))`. |
| `wav_path` | `const char *` | Loads any 16-bit mono/stereo `.wav` Impulse Response directly from microSD into PSRAM partitions. |
| `mix` | `float` (`0.0..1.0`) | Dry/wet blend; bypasses FFT computation completely when `mix <= 0.001` to save CPU. |

---

## 2. Dual-Grain Pitch Shifter & Shimmer Tank (`p4_pitch.h`)

Uses two 180-degree out-of-phase Hann-windowed delay taps (`w1(ph) + w2(ph + 0.5) = 1.0` everywhere) for artifact-free continuous pitch shifting (`-12 .. +12` semitones) with a cross-coupled lowpassed shimmer feedback loop.

```c
void p4_pitch_init(p4_pitch_shifter_t *p, float sample_rate);
void p4_pitch_set(p4_pitch_shifter_t *p, float semitones, float mix, float shimmer_fb);
void p4_pitch_process_block(p4_pitch_shifter_t *p, float *left, float *right, size_t n);
```
| Parameter | Type & Range | DSP / Mathematical Need |
| :--- | :--- | :--- |
| `semitones` | `float` (`-12.0 .. +12.0`) | Pitch shift interval; sets delay read-head sweep rate `phase_inc = (1 - 2^(semitones/12)) / 2048`. |
| `mix` | `float` (`0.0 .. 1.0`) | Dry/wet blend (`+12` semitones + `shimmer_fb = 0.4` creates classic ethereal Shimmer Reverb). |
| `shimmer_fb` | `float` (`0.0 .. 0.78`) | Cross-stereo lowpassed feedback (`tanhf`-saturated) for cascading octave harmonics. |

---

## 3. Audio-Rate Modular Patchbay (`p4_graph.h`)

Dynamic runtime DAG of up to 12 DSP nodes and 24 audio-rate patch cables supporting **Audio Sum (`ADD`)**, **Ring Modulation (`RING_MOD`)**, and **Audio-Rate FM (`FM_MOD`)** with zero heap allocations on Core 1.

```c
void p4_graph_init(p4_graph_t *g);
int  p4_graph_add_node(p4_graph_t *g, const char *name, p4_graph_node_fn_t fn, void *user_ctx);
int  p4_graph_connect(p4_graph_t *g, uint8_t src_node, uint8_t dst_node, p4_graph_conn_mode_t mode, float gain);
void p4_graph_disconnect(p4_graph_t *g, uint8_t conn_idx);
void p4_graph_set_output(p4_graph_t *g, uint8_t node_id);
void p4_graph_process(p4_graph_t *g, float *out_l, float *out_r, size_t n);
```
| Parameter | Type & Range | Architectural Need |
| :--- | :--- | :--- |
| `fn` | `p4_graph_node_fn_t` | Node DSP callback `(in_l, in_r, mod_in, out_l, out_r, n, user_ctx)` executing sample-accurately on Core 1. |
| `src_node`, `dst_node` | `uint8_t` (`0..11`) | Patch cable endpoints. Cables where `src_node >= dst_node` naturally form 1-block (1.33 ms) feedback loops. |
| `mode` | `p4_graph_conn_mode_t` | `P4_CONN_ADD` (mix), `P4_CONN_RING_MOD` (audio-rate AM/ring-mod), or `P4_CONN_FM_MOD` (routes into `dst.mod_in`). |
| `gain` | `float` | Signed cable attenuation / modulation depth. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_convolver_init()` / `load_preset()` / `load_ir()` / `load_wav()` | Core 0 only (**PSRAM**) | Allocates `64` complex FFT partitions + FDL (`~130 KB` PSRAM); `load_wav()` performs blocking SD I/O + forward FFTs. Never call from Core 1. | Load/switch IRs on Core 0 with `mix = 0` (or audio muted) to avoid mid-block FDL pointer races. Keep IR length trimmed to actual audible tail (`<= 2048` samples = `32` partitions halves MAC cost!). |
| `p4_convolver_set_mix()` & `process_block()` | Core 1 `render_cb` | Full 64-partition complex FDL multiply-accumulate + 128-pt PIE FFT/IFFT takes `~14–18%` Core 1 @ 48 kHz. | Run **at most 1** stereo convolver on the master bus; always set `mix = 0.0f` when unused (triggers zero-CPU automatic bypass). |
| `p4_pitch_init/set/process_block` | Core 1 (`~16 KB` SRAM) | `p4_pitch_set()` calls `powf(2.0f, semitones/12)`. `process_block()` runs dual linearly interpolated delay taps + `tanhf` shimmer feedback (`~3–5%` Core 1). | Call `p4_pitch_set()` only when `semitones`/`mix`/`shimmer_fb` changes; bypass when `mix <= 0.001f`. |
| `p4_graph_init/add_node/connect/disconnect/set_output` | Core 0 (or between blocks) | Mutating the node/cable tables while `p4_graph_process()` iterates on Core 1 causes race conditions. | Build the graph on Core 0 before `p4_audio_start()`, or apply cable connect/disconnect mutations inside Core 1's event switch (`P4_EVT_CTRL_VALUE`). |
| `p4_graph_process()` | Core 1 `render_cb` | Allocates per-node stereo scratch buffers (`12 × 3 × 64 × 4 B = ~9 KB`). Always place `p4_graph_t` in `static` DRAM, **never** on the `8 KB` Core 1 stack! | Keep `n == 64` (matches `P4_AUDIO_MAX_BLOCK_FRAMES`); disconnect unused nodes so dead branches don't burn Core 1 cycles. |
