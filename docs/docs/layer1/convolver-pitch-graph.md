---
sidebar_position: 12
title: Convolver, Pitch Shifter & Modular Graph
---

# FFT Convolver, Shimmer Pitch-Shifter & Audio-Rate Patchbay

Three advanced Core 1 DSP routing and spatial modules in **Layer 1 (`sdk/layer1`)**:

| Header | Core / Memory | Responsibility |
| :--- | :--- | :--- |
| [`p4_convolver.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_convolver.h) | Init/Load Core 0 • Process Core 1 (`~130 KB` PSRAM) | Zero-latency uniform partitioned overlap-save stereo FFT convolver (`64`-frame blocks, `128`-pt PIE SIMD FFT, up to `4096`-sample IR) |
| [`p4_pitch.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_pitch.h) | Core 1 (`~32 KB` SRAM, `IRAM_ATTR`) | Real-time `±12` semitone stereo dual-grain Hann-windowed pitch shifter & cross-coupled shimmer feedback tank |
| [`p4_graph.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_graph.h) | Core 1 (`~31 KB` static SRAM) | Dynamic audio-rate modular DAG patchbay (up to 12 DSP nodes, 24 cables: `ADD`, `RING_MOD`, `FM_MOD`) |

---

## 1. Partitioned PIE FFT Convolution Reverb / Cab IR (`p4_convolver.h`)

Implements **zero-latency uniform partitioned overlap-save FFT convolution** (`B = 64` frames, `N = 128`-point complex FFT via ESP-DSP PIE SIMD, real-packed stereo, up to `P4_CONV_MAX_PARTS = 64` partitions = `4096` samples / `~85 ms` @ `48 kHz`) with automatic RMS energy normalization (`0.85 / sqrt(sum(ir^2))`).

```text
Overlap-Save Input:   x_blk = [prev_64 | cur_64] -> X[k] = FFT(x_blk)
Frequency Delay Line: Y[k]  = sum_{p=0}^{P-1} FDL[head - p][k] * H[p][k]
Time Output:          y[n]  = IFFT(Y)[64..127]
```

### Constants, Enum & Struct
```c
#define P4_CONV_BLOCK_SIZE  64
#define P4_CONV_FFT_SIZE    128    /* 2 * P4_CONV_BLOCK_SIZE for overlap-save */
#define P4_CONV_MAX_PARTS   64     /* 64 * 64 = 4096 samples (~85 ms cab/spring/room IR) */

typedef enum {
    P4_IR_SPRING_TANK = 0,  /* Built-in vintage spring reverb IR */
    P4_IR_STUDIO_ROOM,      /* Built-in tight studio room IR */
    P4_IR_CAB_4X12,         /* Built-in resonant 4x12 speaker cabinet IR */
} p4_ir_preset_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `bool p4_convolver_init(p4_convolver_t *c, float sample_rate)` | Core 0 | Allocates PSRAM partition spectrum table (`ir_parts`) and frequency delay line (`fdl`, `~130 KB` total). Returns `false` if PSRAM allocation fails. |
| `void p4_convolver_free(p4_convolver_t *c)` | Core 0 | Frees `ir_parts` and `fdl` PSRAM buffers. |
| `bool p4_convolver_load_preset(p4_convolver_t *c, p4_ir_preset_t preset)` | Core 0 | Generates and FFT-partitions one of the 3 built-in IRs (`P4_IR_SPRING_TANK`, `P4_IR_STUDIO_ROOM`, `P4_IR_CAB_4X12`). |
| `bool p4_convolver_load_ir(p4_convolver_t *c, const float *ir, size_t len)` | Core 0 | RMS-normalizes and FFT-partitions raw float32 mono impulse `ir[0..len-1]` (truncated to `4096` samples). Sets `c->ready = true`. |
| `bool p4_convolver_load_wav(p4_convolver_t *c, const char *wav_path)` | Core 0 | Loads any 16-bit PCM mono/stereo `.wav` IR from microSD into FFT partitions. |
| `void p4_convolver_set_mix(p4_convolver_t *c, float mix)` | Core 0/1 | Sets dry/wet blend (`0.0..1.0`). Values `<= 0.001f` trigger a zero-CPU automatic bypass. |
| `void p4_convolver_process_block(p4_convolver_t *c, float *left, float *right, size_t n)` | Core 1 | Convolves stereo audio **in place** in 64-frame blocks (zero heap alloc). |

---

## 2. Dual-Grain Pitch Shifter & Shimmer Tank (`p4_pitch.h`)

Uses two `180°` out-of-phase Hann-windowed delay taps (`P4_PITCH_BUF_LEN = 4096`, `2048`-sample / `42.6 ms` grain window) where the complementary window identity $\cos(2\pi(\phi + 0.5)) \equiv -\cos(2\pi\phi)$ guarantees exact constant-power crossfading (`w1 + w2 == 1.0f` everywhere) with only a **single `IRAM_ATTR` internal-SRAM LUT lookup per sample**.

### Struct
```c
#define P4_PITCH_BUF_LEN 4096 /* Power of 2 (~85 ms ring @ 48 kHz; ~32 KB stereo) */

typedef struct {
    float    sr;
    float    semitones;      /* Pitch shift in semitones [-12.0 .. +12.0] */
    float    mix;            /* Dry/wet mix [0.0 .. 1.0] */
    float    shimmer_fb;     /* Cross-stereo lowpassed feedback [0.0 .. 0.78] */
    float    phase;          /* Dual-grain crossfade phase [0.0 .. 1.0) */
    uint32_t wr;
    float    lp_l, lp_r;
    float    buf_l[P4_PITCH_BUF_LEN];
    float    buf_r[P4_PITCH_BUF_LEN];
} p4_pitch_shifter_t;
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_pitch_init(p4_pitch_shifter_t *p, float sample_rate)` | Core 0 | Zeroes delay lines and defaults to `+12.0` semitones, `mix = 0.0f`, `shimmer_fb = 0.35f`. Allocate `static p4_pitch_shifter_t` (`~32 KB`, never on stack). |
| `void p4_pitch_set(p4_pitch_shifter_t *p, float semitones, float mix, float shimmer_fb)` | Core 0/1 | Clamps and updates `semitones` (`-12.0..+12.0`), `mix` (`0.0..1.0`), and cross-coupled `shimmer_fb` (`0.0..0.78`). |
| `void p4_pitch_process_block(p4_pitch_shifter_t *p, float *left, float *right, size_t n)` | Core 1 (`IRAM_ATTR`) | Processes stereo audio **in place** using `p4_fast_exp2f()`, single-LUT complementary Hann windows, 1-pole shimmer feedback lowpass (`alpha = 0.35`) with denormal scrubbing, and `p4_fast_tanhf()` saturation. Zero-CPU bypass when `mix <= 0.001f`. |

---

## 3. Audio-Rate Modular Patchbay (`p4_graph.h`)

Dynamic runtime DAG of up to **`12` DSP nodes** and **`24` audio-rate patch cables** with zero heap allocations on Core 1.

### Constants, Enum & Callback
```c
#define P4_GRAPH_MAX_NODES 12
#define P4_GRAPH_MAX_CONNS 24

typedef enum {
    P4_CONN_ADD = 0,   /* Audio sum: dst_in += src_out * gain */
    P4_CONN_RING_MOD,  /* Audio-rate Ring Mod / AM: dst_in *= (1 - gain + gain * src_out) */
    P4_CONN_FM_MOD,    /* Audio-rate modulation bus: dst_mod += src_out * gain */
} p4_graph_conn_mode_t;

typedef void (*p4_graph_node_fn_t)(const float *in_l, const float *in_r,
                                   const float *mod_in,
                                   float *out_l, float *out_r,
                                   size_t n, void *user_ctx);
```

### Functions

| Function | Core | Arguments & Behavior |
| :--- | :-: | :--- |
| `void p4_graph_init(p4_graph_t *g)` | Core 0 | Clears all 12 node slots and 24 cable slots (`output_node = -1`). Allocate `static p4_graph_t` (never on stack). |
| `int p4_graph_add_node(p4_graph_t *g, const char *name, p4_graph_node_fn_t fn, void *user_ctx)` | Core 0 | Registers DSP callback `fn` with label `name` (max 19 chars) and opaque `user_ctx`. Returns node ID (`0..11`) or `-1` if full. |
| `int p4_graph_connect(p4_graph_t *g, uint8_t src_node, uint8_t dst_node, p4_graph_conn_mode_t mode, float gain)` | Core 0/1 | Patches `src_node → dst_node` using `P4_CONN_ADD`, `P4_CONN_RING_MOD`, or `P4_CONN_FM_MOD` scaled by signed `gain`. Back-edges (`src_node >= dst_node`) naturally create 1-block feedback loops. Returns cable index (`0..23`) or `-1`. |
| `void p4_graph_disconnect(p4_graph_t *g, uint8_t conn_idx)` | Core 0/1 | Removes cable `conn_idx` (`0..23`). |
| `void p4_graph_set_output(p4_graph_t *g, uint8_t node_id)` | Core 0/1 | Selects which node's `out_l`/`out_r` is copied to the master stereo output of `p4_graph_process()`. |
| `void p4_graph_process(p4_graph_t *g, float *out_l, float *out_r, size_t n)` | Core 1 | Executes all active nodes in index order, applies all active cables, and copies `nodes[output_node].out_l/r` to `out_l`/`out_r`. |

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_convolver_init/load_*` | **Core 0 only** (`~130 KB` PSRAM) | `load_wav()` performs blocking SD I/O + forward FFTs. | Switch IRs on Core 0 with `mix = 0` to avoid mid-block FDL pointer races; trim IRs to `<= 2048` samples (`32` partitions) to halve MAC cost. |
| `p4_convolver_process_block()` | Core 1 `render_cb` | Full 64-partition FDL MAC + 128-pt PIE FFT/IFFT takes `~14–18%` Core 1 @ 48 kHz. | Run at most 1 stereo convolver on the master bus; set `mix = 0.0f` when unused for automatic bypass. |
| `p4_pitch_*` | Core 1 (`~32 KB` SRAM, `IRAM_ATTR`) | Optimized with `p4_fast_exp2f()`, single-LUT Hann (`w2 = 1 - w1`), and `p4_fast_tanhf()` (`~2–3%` Core 1). | Allocate `static p4_pitch_shifter_t`; set `mix = 0.0f` when unused for zero-CPU bypass. |
| `p4_graph_*` | Build Core 0 • Process Core 1 | Per-node stereo + mod scratch buffers exceed the `8 KB` Core 1 stack — always declare `static p4_graph_t`. | Mutate cables on Core 0 before `p4_audio_start()` or inside Core 1's event switch (`P4_EVT_CTRL_VALUE`) to avoid races. |
