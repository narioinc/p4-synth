---
sidebar_position: 13
title: USB Audio Host & Live Guitar DSP (p4_usb_audio_host.h)
---

# USB Audio Class 1.0/2.0 Host & Live Guitar DSP (`p4_usb_audio_host.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_usb_audio_host.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_usb_audio_host.h)  
**Source**: [`sdk/layer1/audio/p4_usb_audio_host.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/audio/p4_usb_audio_host.c)  
**Reference Firmware**: [`examples/p4-guitarsynth/`](https://github.com/narioinc/p4-synth/tree/main/examples/p4-guitarsynth) (**P4-STRATA**)

`p4_usb_audio_host.h` turns the ESP32-P4's native **USB 2.0 High-Speed (`480 Mbps`) OTG Host controller** into a low-latency **USB Audio Class (UAC 1.0 & UAC 2.0) capture engine**. It streams live, uncompressed `48 kHz` dry instrument or guitar audio from class-compliant USB audio interfaces directly into Core 1's hard-real-time `render_cb`, complete with automatic clock-drift compensation so the USB device's crystal and the ESP32-P4's ES8311 I2S MCLK never slip or click.

---

## 1. End-to-End Architecture & Threading Model

Audio interfaces run on their own internal quartz oscillator (e.g., `48,000.4 Hz`), whereas the Waveshare ESP32-P4's ES8311 DAC is clocked by the P4's APLL (`47,999.8 Hz`). Without asynchronous sample-rate conversion (ASRC), that `~12 ppm` mismatch would cause a buffer overrun or underrun click every ~15–40 seconds.

`p4_usb_audio_host` solves this with a strict **Core 0 / Core 1 lock-free split**:

```text
┌────────────────────────────────────────────────────────────────────────────┐
│ CORE 0 (USB Host Stack — Priority 10 / 9)                                  │
│  1. uac_usb_lib  (prio 10): usb_host_lib_handle_events()                   │
│  2. uac_host_cli (prio  9): hotplug, UAC 1.0/2.0 descriptor parsing,       │
│                             SET_INTERFACE(iface, alt), 4× ISO IN URBs      │
│  3. iso_in_cb(): unpacks S16_LE / S24_3LE / S32_LE → float32 [-1..+1]      │
│                  writes stereo frames into 2048-frame Internal SRAM ring   │
└──────────────────────────────────┬─────────────────────────────────────────┘
                                   │ Lock-Free SPSC Ring (s_ring_w / s_ring_r_idx)
                                   │ Internal SRAM: 2048 × 2 × 4 B = 16 KB
┌──────────────────────────────────▼─────────────────────────────────────────┐
│ CORE 1 (Hard Real-Time Audio Task — p4_audio_rt, Priority 20)              │
│  p4_usb_audio_host_read(in_l, in_r, nframes):                              │
│   1. Measures ring fill error: err = (s_ring_w - s_ring_r_idx) - target    │
│   2. PI controller adjusts fractional read step within [0.996 .. 1.004]    │
│   3. 4-point Catmull-Rom Hermite interpolator outputs click-free float32   │
│   4. Passes directly into your guitar-synth / FX render_cb                 │
└────────────────────────────────────────────────────────────────────────────┘
```

### Memory Footprint (Internal SRAM)
- **Ring buffer**: `2048` stereo frames (`42.67 ms` @ `48 kHz`) × `2 ch` × `sizeof(float)` = **`16 KB`** in `MALLOC_CAP_INTERNAL` (zero PSRAM cache misses on Core 1).
- **USB ISO Transfer Pool**: `4` URBs × `2` packets/URB × `ep_mps` bytes (e.g., `4 × 2 × 392 B = 3.1 KB` for `NUX NMP-03`).
- **Task Stacks**: `4096 B` (`uac_usb_lib`) + `4096 B` (`uac_host_cli`).

---

## 2. Hardware & USB PHY Requirements (ESP32-P4 DWC2)

| Requirement | Detail | Why It Matters |
| :--- | :--- | :--- |
| **USB Speed Mode** | **Native High-Speed (`480 Mbps`)** (`force_full_speed = false`) | UAC 2.0 interfaces (like **NUX Mighty Plug Pro**, **Focusrite**, **Audient**) require USB 2.0 High-Speed. Calling `usb_dwc_ll_hcfg_set_fsls_supp_only()` breaks UAC 2.0 enumeration. |
| **Root Port Power** | `root_port_unpowered = true` → `80 ms` delay → `usb_host_lib_set_root_port_power(true)` | Ensures a clean VBUS power-on reset for bus-powered interfaces on the Waveshare ESP32-P4 USB-A Host port. |
| **Full-Speed UAC 1.0 Fallback** | Set `force_full_speed = true` only if using a legacy FS-only hub or FS UAC 1.0 dongle that fails HS negotiation. | Forces DWC2 into FS/LS mode (`12 Mbps`), identical to `p4_usb_midi`. |
| **Coexistence with `p4_usb_midi`** | Set `install_usb_host = false` if `p4_usb_midi_start()` already installed the USB Host library. | Prevents duplicate `usb_host_install()` calls (`ESP_ERR_INVALID_STATE` is also handled gracefully). |

### Bench-Verified Reference Device: NUX Mighty Plug Pro (`1fc9:8260`, `NUX NMP-03`)
- **USB Speed**: High-Speed (`480 Mbps`)
- **Class / Protocol**: **UAC 2.0** (`bInterfaceProtocol = 0x20`), fixed `48,000 Hz` internal clock
- **Capture Endpoint**: `Interface 1`, `Alt Setting 1`, `EP 3 IN` (`0x83`), Isochronous Asynchronous
- **Packet Geometry**: `wMaxPacketSize = 392 B`, `bInterval = 4` (`2^(4-1) = 8` microframes = `1.0 ms` per packet = `48` stereo frames × `8 B/frame = 384 B` nominal, `49` frames = `392 B` max)
- **Sample Format**: `S32_LE` (24-bit signed audio MSB-aligned in bits `[31:8]`)
- **Observed Steady-State Telemetry**: `16,500+` packets, `fill = 190/192` frames, `overruns = 0`, `underruns = 0`

---

## 3. UAC 1.0 & UAC 2.0 Descriptor Parsing & Activation

When a USB device attaches (either at boot via periodic 500 ms bus scan or via hotplug `USB_HOST_CLIENT_EVENT_NEW_DEV`), `parse_uac_capture_stream()` walks the raw configuration descriptor:

1. **Interface Match**: Looks for `bInterfaceClass == 0x01` (`USB_CLASS_AUDIO`), `bInterfaceSubClass == 0x02` (`USB_SUBCLASS_AUDIOSTREAM`), `bAlternateSetting > 0`, and `bNumEndpoints > 0`.
   - `bInterfaceProtocol == 0x20` → **UAC 2.0** (`uac_ver = 2`).
   - Otherwise → **UAC 1.0** (`uac_ver = 1`).
2. **Class-Specific Format Extraction (`0x24` `CS_INTERFACE`)**:
   - **UAC 2.0**: Reads `bNrChannels` from `AS_GENERAL` (`sub = 0x01`, offset `10`), and `bSubslotSize` (`offset 4`) + `bBitResolution` (`offset 5`) from `FORMAT_TYPE_I` (`sub = 0x02`).
   - **UAC 1.0**: Reads `bNrChannels` (`offset 4`), `bSubframeSize` (`offset 5`), and `bBitResolution` (`offset 6`) from `FORMAT_TYPE_I`.
3. **Isochronous IN Endpoint Match**:
   - Selects the first `ISOC IN` endpoint (`(bEndpointAddress & 0x80) != 0`) with `wMaxPacketSize >= 32` — explicitly skipping 3-byte / 4-byte asynchronous feedback endpoints.
4. **Activation (`SET_INTERFACE`)**:
   - Submits a standard USB Control Transfer (`bmRequestType = 0x01`, `bRequest = 0x0B`, `wValue = alt_setting`, `wIndex = iface_num`).
   - **Critical Implementation Detail**: The wait loop actively pumps `usb_host_client_handle_events(s_client, pdMS_TO_TICKS(10))` until `ctrl_xfer_cb` fires (typically `~36 ms`). Blocking on a semaphore without pumping client events would deadlock the control callback.
5. **Quad-Buffered ISO IN Submission**:
   - Allocates `4` isochronous transfers (`UAC_NUM_ISO_URBS = 4`), each with `2` packets (`UAC_PKTS_PER_URB = 2`, i.e., `2 ms` per URB), and submits all 4 immediately.
   - Each completion callback (`iso_in_cb`) unpacks samples into the ring and immediately resubmits its URB, keeping 3 URBs (`6 ms`) permanently queued in the DWC2 DMA scheduler.

---

## 4. PCM Unpacking Formats

`unpack_sample()` converts every supported UAC PCM wire format into normalized IEEE-754 `float32` in `[-1.0, +1.0]`:

| `subslot_bytes` | Wire Format | Unpacking Formula | Typical Devices |
| :-: | :--- | :--- | :--- |
| **`4`** | `S32_LE` (24-bit in 32-bit MSB-aligned, or 32-bit) | `(int32_t)(b0 \| b1<<8 \| b2<<16 \| b3<<24) / 2147483648.0f` | UAC 2.0 interfaces (NUX Mighty Plug Pro, Focusrite, Audient, Motu) |
| **`3`** | `S24_3LE` (packed 24-bit little-endian) | Sign-extended `int32_t` (`s24 << 8 >> 8`) `/ 8388608.0f` | UAC 1.0 24-bit interfaces (Behringer UMC, iRig HD, Steinberg) |
| **`2`** | `S16_LE` (signed 16-bit little-endian) | `(int16_t)(b0 \| b1<<8) / 32768.0f` | UAC 1.0 16-bit dongles, cheap USB guitar cables |

Mono interfaces (`channels == 1`) are automatically dual-mono duplicated to both `left` and `right` ring channels.

---

## 5. PI-Controlled 4-Point Hermite Drift-Compensating Resampler

Inside `p4_usb_audio_host_read()` on Core 1:

### 1. Priming Phase
When streaming starts, output is zero-filled until `avail = (s_ring_w - s_ring_r_idx) >= target_fill_frames` (default `192` frames = **`4.0 ms`**). Once primed, 4 consecutive stereo frames are loaded into the Hermite history registers `s_hist_l[0..3]` / `s_hist_r[0..3]`.

### 2. Proportional-Integral (PI) Clock-Lock Loop
Once per audio block (`64` or `128` frames), the fill error drives a gently damped PI controller:

```c
float err = (float)((int32_t)avail - (int32_t)target);
s_pi_integ += err * 1.5e-8f;                      // Integral gain Ki = 1.5e-8
s_pi_integ  = clamp(s_pi_integ, -0.002f, +0.002f); // ±0.20% integral clamp
double step = 1.0 + (double)(err * 6.0e-6f + s_pi_integ); // Kp = 6.0e-6
step        = clamp(step, 0.996, 1.004);          // ±0.40% max slew (±7 cents)
```

- **Inaudible Pitch Deviation**: Under normal crystal drift (`±50 ppm`), `step` stays within `1.00000 ± 0.00005` (`< 0.09` cents — orders of magnitude below the human threshold of pitch perception).
- **Jitter Immunity**: Even if a USB microframe arrives `±1 ms` (`±48` frames) late, `err * Kp = 0.000288` smoothly absorbs the jitter without ever emptying the ring.

### 3. 4-Point Catmull-Rom Hermite Interpolation
For every output sample at fractional phase `t = (float)s_frac_pos ∈ [0, 1)`:

```c
c0 = y1
c1 = 0.5f * (y2 - y0)
c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3
c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2)
out = ((c3 * t + c2) * t + c1) * t + c0
```

This provides continuous first-derivative (`C1`) reconstruction with far lower high-frequency roll-off and aliasing than linear interpolation, at only 7 FLOPs per channel.

---

## 6. End-to-End Round-Trip Latency Budget

| Stage | Samples @ 48 kHz | Time (ms) | Notes |
| :--- | :-: | :-: | :--- |
| USB Interface ADC + Packetizer | ~48–96 | `1.0–2.0 ms` | Interface hardware dependent |
| USB ISO IN Packet (`bInterval=4`) | `48` | `1.00 ms` | 1 ms USB microframe cadence |
| Drift-Compensating Ring (`target_fill_frames`) | `192` (default) | `4.00 ms` | Tunable down to `96` (`2.0 ms`) |
| Core 1 DSP Block (`block_frames = 128`) | `128` | `2.67 ms` | Or `64` frames (`1.33 ms`) |
| I2S DMA + ES8311 DAC | `128` | `2.67 ms` | Double-buffered DMA |
| **Total Guitar-to-Headphones** | **~544–592** | **`~11.3–12.3 ms`** | Feels instantaneous (equivalent to standing ~3.8 m from a guitar amp) |

---

## 7. Complete API Reference (`p4_usb_audio_host.h`)

### `p4_usb_audio_host_config_t`
```c
typedef struct {
    uint32_t sample_rate;        /* Desired sample rate (default 48000 Hz) */
    uint16_t target_fill_frames; /* Target jitter ring fill in stereo frames (default 192 = 4 ms) */
    bool     force_full_speed;   /* false = native HS 480 Mbps (required for UAC 2.0) */
    bool     install_usb_host;   /* true = call usb_host_install() if not already installed */
} p4_usb_audio_host_config_t;

#define P4_USB_AUDIO_HOST_CONFIG_DEFAULT() { \
    .sample_rate        = 48000,             \
    .target_fill_frames = 192,               \
    .force_full_speed   = false,             \
    .install_usb_host   = true,              \
}
```

### `p4_usb_audio_host_status_t`
```c
typedef struct {
    bool     connected;          /* USB audio device attached and claimed */
    bool     streaming;          /* ISO IN URBs actively delivering audio */
    uint16_t vid;                /* USB Vendor ID (e.g. 0x1FC9) */
    uint16_t pid;                /* USB Product ID (e.g. 0x8260) */
    uint8_t  uac_version;        /* 1 = UAC 1.0, 2 = UAC 2.0 */
    uint8_t  channels;           /* 1 (mono) or 2 (stereo) */
    uint8_t  subslot_bytes;      /* 2 (S16), 3 (S24_3LE), or 4 (S32_LE) */
    uint8_t  bit_depth;          /* 16, 24, or 32 */
    uint16_t ep_mps;             /* ISO IN endpoint wMaxPacketSize */
    uint32_t rx_packets;         /* Total completed ISO IN packets */
    uint32_t rx_frames;          /* Total stereo frames unpacked */
    uint32_t overruns;           /* Ring buffer overrun count (should stay 0) */
    uint32_t underruns;          /* Ring buffer underrun count (should stay 0) */
    uint32_t ring_fill;          /* Live ring fill in stereo frames */
    float    peak_l;             /* Left peak [0..1] (soft-decays 0.65× per query) */
    float    peak_r;             /* Right peak [0..1] (soft-decays 0.65× per query) */
    int32_t  raw_peak_i32;       /* Diagnostic max abs raw integer sample */
    char     product_name[64];   /* ASCII USB Product String descriptor */
} p4_usb_audio_host_status_t;
```

### Functions

| Function | Core | Blocking / RT-Safe | Description |
| :--- | :-: | :-: | :--- |
| `esp_err_t p4_usb_audio_host_start(const p4_usb_audio_host_config_t *cfg)` | Core 0 | Init only | Allocates the 16 KB internal SRAM ring, optionally installs the HS USB Host library, and spawns `uac_usb_lib` + `uac_host_cli`. Pass `NULL` for defaults. |
| `void p4_usb_audio_host_get_status(p4_usb_audio_host_status_t *out)` | Core 0 | Lock-free | Copies live connection, format, overrun/underrun counters, and decaying peak meters for UI rendering. |
| `size_t p4_usb_audio_host_read(float *left, float *right, size_t num_frames)` | Core 1 | **Hard-RT, lock-free, zero-alloc** | Reads `num_frames` of drift-compensated stereo `float32` audio into `left`/`right`. Zero-fills and returns `0` if no device is streaming or while priming. |

---

## 8. Guitar-to-Synth DSP Best Practices (Lessons from P4-STRATA)

Raw electric guitar pickups behave very differently from line-level synthesizer oscillators. When building guitar-synth or multi-FX firmware on Layer 1, apply these proven patterns from [`examples/p4-guitarsynth/main/guitar_dsp.c`](https://github.com/narioinc/p4-synth/blob/main/examples/p4-guitarsynth/main/guitar_dsp.c):

### 1. Eliminating Low-String Buzz (`E2 = 82.4 Hz`)
- **Problem**: A single-stage fast envelope follower (`|x|`) rectifies an `82 Hz` low-E string into a `164 Hz` ripple. Feeding that rippled envelope into a resonant filter cutoff or waveshaper causes harsh intermodulation buzz on the low strings while the high strings (`E4 = 330 Hz`) sound clean.
- **Solution**:
  1. **2-Stage 75 Hz High-Pass Filter** (`y[n] = 0.9902 * (y[n-1] + x[n] - x[n-1])` cascaded twice) to strip sub-fundamental pickup thump and DC offset.
  2. **Low-String Balance Trim**: A 1-pole LPF at `~190 Hz` subtracted at `0.38×` (`-3.5 dB` below `190 Hz`) equalizes low-string and high-string energy before nonlinear shapers.
  3. **2-Stage Smoothed Envelope (`s_env_smooth`)**: Cascade a second smoothing stage (`~11.5 ms` time constant) after the peak detector so cutoff modulation is completely ripple-free even on open low E.

### 2. Analog-Style Sub-Octave Divider Without Pitch-Tracking Lag
Instead of FFT/YIN pitch detection (which adds `10–25 ms` latency and glitches on chords), use a **low-pass filtered Schmitt-trigger flip-flop divider** (`s_sub_lp` → hysteresis threshold `±0.008` → toggle `s_sub1_ff` for `-1 Oct` and `s_sub2_ff` for `-2 Oct`, smoothed by a 1-pole LPF and amplitude-modulated by `s_env_smooth`). Latency is **0 samples** and it tracks bends and vibrato identically to classic analog octave pedals.

### 3. Anti-Crackle Bitcrusher (`p4_bitcrusher_t` in `p4_fx.h`)
Layer 1's `p4_bitcrusher_process_block()` uses **mid-tread truncation (`truncf`)** around zero (preventing `±1 LSB` noise-floor chatter on decaying guitar tails) followed by a warm 1-pole DAC reconstruction lowpass filter (`lp_l`/`lp_r`). Always use `p4_bitcrusher_t` or apply a `0.5 ms` amplitude ramp when gating/chopping guitar audio.

### 4. Gate-Aware Wet-Bus Auto-Makeup AGC
Bandpass, vocal formant, and ambient granular engines naturally output `6–10 dB` less RMS energy than saw/wavefold lead engines. Track the wet bus envelope **only while the input noise gate is open (`gate_open > 0.35`)** and apply a smooth auto-makeup gain (`1.0× .. 3.4×`) targeting `~0.28` RMS. Because the AGC freezes when you stop playing, it never pumps background pickup hum.

### 5. Protecting PSRAM Bandwidth on 7" DSI Boards
When the 7" `1280×720` DSI display is active, PSRAM bandwidth is shared with the LCD DMA controller. Keep high-frequency per-sample random-access buffers (such as `P4-STRATA`'s `16384`-frame stereo `FREEZE` / granular buffer stored as `int16_t` = `64 KB`) in **Internal SRAM** (`MALLOC_CAP_INTERNAL`), hoist expensive `powf()` calls to control rate (`if ((i & 7) == 0)`), and use `block_frames = 128` (`2.67 ms` deadline) when combining heavy reverb + pitch shifting + drums.

### 6. Mastering Ceiling (`soft_ceiling()`)
Follow `p4_compressor_t` with a `C1`-continuous soft-knee ceiling that is strictly linear below `0.78` and smoothly rounds peaks into `0.96` via `fast_tanh()`:
```c
static inline float soft_ceiling(float x) {
    float ax = fabsf(x);
    if (ax <= 0.78f) return x;
    float excess = ax - 0.78f;
    float rounded = 0.78f + 0.18f * fast_tanh(excess * (1.0f / 0.18f));
    return (x < 0.0f) ? -rounded : rounded;
}
```

---

## 9. Minimal Working Guitar-FX Firmware Example

```c
#include "p4synth/p4synth.h"
#include "p4synth/p4_audio.h"
#include "p4synth/p4_fx.h"
#include "p4synth/p4_usb_audio_host.h"

static p4_moog_ladder_t s_ladder_l, s_ladder_r;
static p4_tape_delay_t  s_delay;
static p4_fdn_reverb_t  s_reverb;
static float s_env = 0.0f;

static void guitar_render_cb(float *out_l, float *out_r, size_t nframes, void *ctx)
{
    (void)ctx;
    static float in_l[128], in_r[128];

    /* 1. Pull drift-compensated 48 kHz dry guitar from USB Audio Host */
    p4_usb_audio_host_read(in_l, in_r, nframes);

    /* 2. Envelope-controlled resonant Moog ladder synth filter */
    for (size_t i = 0; i < nframes; i++) {
        float mono = 0.5f * (in_l[i] + in_r[i]) * 2.5f;
        float ax = fabsf(mono);
        s_env += (ax > s_env ? 0.012f : 0.0005f) * (ax - s_env);

        if ((i & 7u) == 0) {
            float cut = 220.0f + s_env * 4200.0f;
            p4_moog_set(&s_ladder_l, cut, 0.72f, 1.8f);
            p4_moog_set(&s_ladder_r, cut, 0.72f, 1.8f);
        }
        out_l[i] = p4_moog_process(&s_ladder_l, mono);
        out_r[i] = p4_moog_process(&s_ladder_r, mono);
    }

    /* 3. Stereo Tape Delay + 4x4 Hadamard FDN Reverb */
    p4_tape_delay_process_block(&s_delay, out_l, out_r, nframes);
    p4_fdn_reverb_process_block(&s_reverb, out_l, out_r, nframes);
}

void app_main(void)
{
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    cfg.block_frames = 128; /* 2.67 ms per block — extra headroom for heavy FX */
    ESP_ERROR_CHECK(p4synth_init(&cfg));

    p4_moog_init(&s_ladder_l, 48000.0f);
    p4_moog_init(&s_ladder_r, 48000.0f);
    p4_tape_delay_init(&s_delay, 48000.0f, 1400);
    p4_tape_delay_set(&s_delay, 380.0f, 0.40f, 0.25f, 0.20f);
    p4_fdn_reverb_init(&s_reverb, 48000.0f);
    p4_fdn_reverb_set(&s_reverb, 0.72f, 0.40f, 0.30f);

    /* Start Core 1 audio output */
    p4_audio_config_t acfg = {
        .sample_rate       = 48000,
        .block_frames      = 128,
        .volume_pct        = 92,
        .enable_speaker_pa = true,
        .render_cb         = guitar_render_cb,
    };
    ESP_ERROR_CHECK(p4_audio_init(&acfg));
    p4_audio_set_gain(1.8f);
    ESP_ERROR_CHECK(p4_audio_start());

    /* Start USB Audio Class 1.0/2.0 Host capture on Core 0 */
    p4_usb_audio_host_config_t ucfg = P4_USB_AUDIO_HOST_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(p4_usb_audio_host_start(&ucfg));
}
```
