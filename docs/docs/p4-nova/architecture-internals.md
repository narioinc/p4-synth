---
sidebar_position: 2
title: P4-NOVA Firmware Internals (nova_engine.h / nova_ui.h)
---

# P4-NOVA Firmware Internals

P4-NOVA (`firmware/p4-base/main/`) serves as the reference blueprint for writing production-grade C synthesizers on the Layer 1 SDK.

## Source Files
- `firmware/p4-base/main/main.c` — Boot orchestration, `p4_sd_init()`, audio/MIDI/SDIO startup, serial `WIFI` provisioning task, and 16 FPS UI loop.
- `firmware/p4-base/main/nova_engine.h` / `nova_engine.c` — Core 1 real-time 4-track DSP engine, sequencer, arpeggiator, PSRAM delay/reverb, and project persistence.
- `firmware/p4-base/main/nova_ui.h` / `nova_ui.c` — 31-control Layer 1 registry (`P4_WIDGET_*`) and 5-page 240×240 RGB565 renderer.

## Core Data Structures (`nova_engine.h`)

### `nova_project_t` (Binary SD Card Format)
```c
typedef struct {
    uint32_t magic;    /* 0x4E4F5641 ("NOVA") */
    uint32_t version;  /* 1 */
    float    bpm;      /* Clamped 40..240 BPM */
    float    swing;    /* 0.0..0.45 */
    float    delay_mix, delay_fb, reverb_mix, drive;
    nova_track_cfg_t tracks[NOVA_NUM_TRACKS];
} nova_project_t;
```
Saved verbatim via `p4_sd_save_blob("projects/slot_X.p4p", &s_proj, sizeof(s_proj))`.

### `nova_ui_snapshot_t` (Core 1 → Core 0 Lock-Free UI Snapshot)
`nova_engine_get_snapshot()` copies current playhead step, per-track peak meters, 120-sample oscilloscope waveform, toast notifications, and active track parameters into a Core 0 snapshot struct so `nova_ui_render()` never blocks Core 1 audio.

## Control ID Map (`300..346` + `114`)

| Group | Control IDs | Widget Type | Purpose |
| :--- | :--- | :--- | :--- |
| **Transport** | `300..305` | `P4_WIDGET_BUTTON` (LED) | `PLAY`, `REC`, `ARP`, `TAPE SD`, `GEN`, `MUTE` |
| **Pages** | `310..314` | `P4_WIDGET_BUTTON` (LED) | `MIX`, `SEQ`, `SYNTH`, `FX`, `SD CARD` |
| **Track & SD** | `320..324` | `ENCODER` + `BUTTON` | `TRACK`, `SAMPLE`, `SD SLOT`, `SAVE SD`, `LOAD SD` |
| **Synth** | `330..333` | `P4_WIDGET_KNOB` | `Shape` (CC 70), `Timbre` (CC 1), `Cutoff` (CC 74), `Reso` (CC 71) |
| **Envelope** | `334..337` | `P4_WIDGET_KNOB` | `Attack` (CC 73), `Decay` (CC 75), `Sustain` (CC 76), `Release` (CC 72) |
| **FX & Mix** | `340..346`, `114` | `KNOB` + `SLIDER` | `BPM`, `Trk Vol`, `Delay` (CC 94), `Dly FB`, `Reverb` (CC 91), `Drive`, `Master` (CC 7) |

## Real-Time DSP Hardening Patterns Demonstrated
1. **Unconditionally Stable Chamberlin SVF**: Frequency coefficient clamped `<= 0.85` (`fminf(cut / sr, 0.14f)`) with filter state reset on voice retrigger.
2. **Anti-Denormal Flushing**: `flush_denormal(x)` zeros subnormal floats (`< 1e-18f`) and `NaN`s in SVF, FM `mod_env`, delay, and reverb comb/allpass lines.
3. **Soft-Clipped Delay Feedback**: `tanhf(mix + fb * tap)` prevents runaway self-oscillation.
4. **Per-Step Gate Note-Off & All-Notes-Off**: Clean release on step gate expiry, `MUTE`, and `PLAY` stop — zero stuck drones.
5. **Measured Performance**: ~`13–32%` Core 1 DSP load across all 4 engines + PSRAM Delay + Stereo Reverb + Tape Tap at 48 kHz / 1.33 ms, **`0` xruns**, and **67 ms / 7.6 KB** full-screen Virtual Display refresh.
