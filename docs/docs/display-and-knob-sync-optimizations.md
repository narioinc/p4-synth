---
id: display-and-knob-sync-optimizations
title: Virtual Display & Realtime Knob Sync Optimization Audit
sidebar_label: Display & Knob Sync Audit
---

# Virtual Display & Realtime Knob Sync — Code Review & Optimization Plan

This document audits the end-to-end data path for:
1. **Virtual Display rendering** (`ESP32-P4 framebuffer -> 4-bit SDIO -> ESP32-C6 -> Wi-Fi/TCP WebSocket -> Browser Canvas`), and
2. **Realtime bidirectional knob / control status sync** (`USB-MIDI / Physical HW <-> ESP32-P4 p4_controls <-> SDIO <-> ESP32-C6 <-> Browser WebUI`).

Every finding below is tied to exact source files and line numbers, followed by a prioritized, concrete optimization roadmap.

---

## End-to-End Architecture & Current Bottleneck Map

```mermaid
flowchart LR
    subgraph P4["ESP32-P4 (Core 0)"]
        UI["UI Draw Task\n(p4_gfx_* -> PSRAM s_fb)"]
        MIDI["USB-MIDI / HW Scanner\n(p4_ctrl_set_value)"]
        SDIO_TX["sdio_link_task\n(hash + RLE + 33ms ctrl flush)"]
    end

    subgraph LINK["4-bit SDIO (10 MHz, 4 KB slots)"]
        Q_RX["C6 SDIO_RX_BUFS = 14\n(P4 -> C6)"]
        Q_TX["C6 SDIO_TX_BUFS = 4\n(C6 -> P4, NO MUTEX)"]
    end

    subgraph C6["ESP32-C6 (100 Hz tick, 5.7 KB TCP_SND_BUF)"]
        RX_TASK["sdio_slave_rx_task\n(blocking ws_broadcast)"]
        HTTPD["httpd ws_handler\n(drops if 4 TX slots full)"]
    end

    subgraph WEB["Browser WebUI (webui/src/main.ts)"]
        WS["WebSocket onmessage\n(rAF paint, no FRAME_END)"]
        KNOB["SVG Knobs / Sliders / Buttons\n(no drag-lock, 33ms overwrite throttle)"]
    end

    UI -->|"No double-buffer / race"| SDIO_TX
    MIDI -->|"Drops ctrl_id >= 64!"| SDIO_TX
    SDIO_TX -->|"1 pkt per ctrl + 6 FB stripes/tick"| Q_RX
    Q_RX --> RX_TASK
    RX_TASK -->|"Blocks on 5.7 KB TCP_SND_BUF!"| WS
    WS --> KNOB
    KNOB -->|"Drops rapid button edges / WebMIDI unthrottled"| HTTPD
    HTTPD --> Q_TX
    Q_TX --> SDIO_TX
```

---

## Part 1 — Root Causes: Why Virtual Display Rendering Is Slow & Janky

### D1. `[CRITICAL]` C6 lwIP TCP Send Buffer Is Only 5.7 KB — Blocking `sdio_slave_rx_task` Every Frame
- **Where:**
  - `firmware/c6-radio/build/config/sdkconfig.h` (`CONFIG_LWIP_TCP_SND_BUF_DEFAULT 5760`, `CONFIG_LWIP_TCP_WND_DEFAULT 5760`, `CONFIG_FREERTOS_HZ 100`)
  - `firmware/c6-radio/main/main.c:89-118` (`ws_broadcast` -> `httpd_ws_send_frame_async`)
- **What happens:**
  - A single 240×240 display update (4–6 PackBits RLE packets × 1.5–3 KB = **8–15 KB**) exceeds C6's entire **5,760-byte** TCP send buffer (~4 MSS segments).
  - `httpd_ws_send_frame_async()` writes synchronously into the blocking lwIP TCP socket while holding `s_ws_tx_mux`. The moment 5.7 KB is in flight over Wi-Fi, **`sdio_slave_rx_task` stalls inside TCP `send()`** waiting for browser ACKs.
  - While `sdio_slave_rx_task` is stalled, all 14 `SDIO_RX_BUFS` fill up -> P4's `essl_send_packet(..., 100)` blocks `sdio_link_task` for 100 ms per packet -> after 6 consecutive timeouts (`sdk/layer1/net/p4_sdio_link.c:72-76`), P4 **hard-resets C6 via GPIO54**, killing the WebSocket.
  - If a stale/backgrounded browser tab is in `s_ws_fds[0..3]`, `ws_broadcast()` stalls on the dead/slow socket for every single display stripe and control update before reaching the active tab.
- **Optimization:**
  1. In `firmware/c6-radio/sdkconfig.defaults`, raise `CONFIG_LWIP_TCP_SND_BUF_DEFAULT=32768`, `CONFIG_LWIP_TCP_WND_DEFAULT=32768`, `CONFIG_LWIP_TCP_RECVMBOX_SIZE=16`, and `CONFIG_FREERTOS_HZ=1000`.
  2. Set short non-blocking/bounded `SO_SNDTIMEO` (e.g., `20 ms`) on WebSocket fds in `ws_add_client()`, and check socket writability (`select`/non-blocking send) so a slow client drops display frames rather than stalling `sdio_slave_rx_task` or disconnecting healthy clients.
  3. **Decouple Display vs. Control priority on C6**: keep a separate tiny ring/slot for display frames that uses **drop-oldest** semantics when Wi-Fi is congested, while control/telemetry/LED packets always take a high-priority lane and are never blocked behind stale display stripes.

### D2. `[CRITICAL]` Single-Buffered PSRAM Framebuffer Race -> Tearing, Flicker & 2× Wasted Bandwidth
- **Where:**
  - `sdk/layer1/display/p4_display.c:11-50, 91-106`
  - `sdk/layer1/net/p4_sdio_link.c:83-100, 151-238, 483-486`
  - `firmware/p4-base/main/main.c:149-155`, `examples/p4-studio/main/main.c:459-464`
- **What happens:**
  - There is only ONE `240×240` RGB565 framebuffer (`s_fb`) in PSRAM with **zero synchronization** between the UI draw task and `sdio_link_task`.
  - UI routines (`nova_ui_render()`, `draw_ui()`) erase backgrounds (`p4_gfx_fill_rect`) and then draw scopes/spectra/text on top. Simultaneously, `sdio_link_task` polls `p4_display_flush(false)` every 33 ms and reads/hashes `s_fb` mid-draw.
  - This hashes half-erased bands, streams torn frames to the browser, then re-hashes the finished band 33 ms later and streams it **again** — doubling Wi-Fi traffic while causing visible flicker.
  - Because `p4_display_flush(false)` is called by `sdio_link_task` on a 33 ms timer instead of by the UI task at frame completion (`p4_display_commit()`), a 48 ms draw loop (`p4-studio`) or 60 ms draw loop (`p4-nova`) beats against the 33 ms flush timer, producing uneven 10–15 FPS stutter.
- **Optimization:**
  1. Introduce **double-buffered frame snapshots** (`s_draw_fb` + `s_tx_fb`, only 115 KB extra in 32 MB PSRAM — `< 0.4%` of PSRAM!) with an explicit `p4_display_present()` / `p4_display_flush()` called by the UI task **at end-of-frame**.
  2. On `p4_display_present()`, swap pointers (or copy only the dirty `[dy0..dy1]` rows into `s_tx_fb`) under a brief spinlock/mutex and signal `sdio_link_task` via `xTaskNotifyGive()` — **zero polling delay, zero tearing, zero half-drawn band hashes**.

### D3. `[HIGH]` Per-Stripe TCP/Wi-Fi Packet Fragmentation & No End-of-Frame Marker
- **Where:**
  - `sdk/layer1/net/p4_sdio_link.c:175-210`
  - `firmware/c6-radio/main/main.c:61, 193-199`
  - `webui/src/main.ts:39-57, 94-179`
- **What happens:**
  - `TCP_NODELAY = 1` + per-stripe `ws_broadcast()` turns one display frame (4–10 bands) into **4–10 separate WebSocket frames and 4–10 separate 802.11 Wi-Fi packets**, incurring huge Wi-Fi MAC airtime overhead and jitter.
  - `stream_fb_stripes()` stops packing bands as soon as it hits a single unchanged band (`p4_sdio_link.c:185`), even if the next band changed and plenty of room remains in the 4 KB packet.
  - Each sent band is hashed **twice** from PSRAM (`p4_sdio_link.c:171/184` and again at `202`), plus copied an extra time (`chunk[]` -> `s_tx_buf[]` inside `sdio_send_packet()`).
  - There is **no `FRAME_END` flag** in `p4_link_fb_rect_hdr_t.reserved`, so `scheduleCanvasPaint()` in `webui/src/main.ts` triggers `ctx.putImageData()` mid-frame across multiple `requestAnimationFrame` ticks — creating visible top-to-bottom wiping/tearing.
- **Optimization:**
  1. Pack **multiple dirty rectangles** (skipping clean bands!) into a single multi-rect binary frame (`P4_LINK_MSG_FB_BATCH`, up to 4 KB per SDIO packet, or coalesced on C6 up to ~8–12 KB per single WebSocket binary frame) with a `P4_FB_FLAG_FRAME_END` bit on the final packet of a frame.
  2. Cache the already-computed `nh` hash in a small stack array (`uint32_t band_hashes[32]`) instead of re-hashing PSRAM after TX, and encode directly into `s_tx_buf + sizeof(p4_link_hdr_t)` to eliminate the 4 KB `memcpy`.
  3. On the WebUI (`webui/src/main.ts`), accumulate decoded rects into `imgData` and **only call `scheduleCanvasPaint()` when `FRAME_END` arrives** (or after a 40 ms watchdog fallback) so the browser presents atomic, tear-free frames.

### D4. `[HIGH]` `virtual_display_flush_cb` Discards Horizontal Dirty Bounds (`x, w`)
- **Where:** `sdk/layer1/net/p4_sdio_link.c:86-99`
- **What happens:**
  - `p4_display.c` tracks `(s_dx0, s_dy0, s_dx1, s_dy1)`, but `virtual_display_flush_cb()` ignores `x` and `w` and always scans full 240 px rows across `FB_BAND_H = 8`.
  - When a small meter, step cursor, or parameter bar updates on one side of the screen, all 240 pixels across the band are hashed and encoded.
- **Optimization:**
  - Switch to a **tile grid** (e.g., `30×30` or `40×24` tiles, or `16×16` tiles = 225 tiles, 1 byte/tile dirty bitmask) or preserve `[x0..x1]` per 8-row band. Updating a `24×24` cursor or knob popup then transmits ~90% fewer pixels.

### D5. `[MEDIUM]` `s_web_client_connected` Never Resets to `false` + Fixed 5–10 ms Sleep Cadence
- **Where:**
  - `sdk/layer1/net/p4_sdio_link.c:28, 377, 429, 525`
  - `firmware/c6-radio/main/main.c:72-77, 389`
- **What happens:**
  - Once a single browser connects, `s_web_client_connected` stays `true` forever even after all browsers close (`c6-radio` never notifies P4 when `ws_client_count()` drops to 0). P4 wastes Core 0 CPU and SDIO bandwidth streaming display frames that C6 immediately drops (`c6-radio/main/main.c:195`).
  - `sdio_link_task` polls `essl_get_packet(..., 2)` and unconditionally sleeps `5 ms` (`s_fb_cur_band < s_fb_end_band`) or `10 ms` (idle), adding unnecessary latency to both display bursts and incoming WebUI control packets.
- **Optimization:**
  - Send a lightweight `P4_LINK_MSG_CLIENT_COUNT` (1 byte) from C6 -> P4 whenever `ws_client_count()` transitions `0 <-> >0`.
  - Stream an entire frame's compressed packets immediately in one tight burst (yielding 1 ms between bursts, interleaved with non-blocking `essl_get_packet(..., 0)`), and wake `sdio_link_task` via `xTaskNotifyGive()` on new frames or dirty controls instead of sleeping 10–33 ms.
  - Evaluate increasing SDIO clock from `10 MHz` to `20 MHz` (80 Mbps 4-bit) with CRC/error telemetry fallback to `10 MHz`.

---

## Part 2 — Root Causes: Why Realtime Knob Status Sync Is Erratic, Slow, or Broken

### K1. `[SHOWSTOPPER BUG]` Hard `ctrl_id >= 64` Cutoff Silently Drops ALL P4-NOVA & Layer 2 FM1 Knob Syncs
- **Where:**
  - `sdk/layer1/net/p4_sdio_link.c:29-30, 493-502, 572-578`
  - `firmware/p4-base/main/nova_engine.h:37-76` (`NOVA_CTRL_VOLUME = 114`, `NOVA_CTRL_PLAY..GAIN = 300..347`)
  - `sdk/layer2-fm1/core/fm1_virt.c:295, 307` (`FM1_CTRL_ENC_BASE` / `FM1_CTRL_BTN_BASE >= 100`)
  - `sdk/layer1/include/p4synth/p4_controls.h:11` (`P4_MAX_CONTROLS = 96`)
- **What happens:**
  ```c
  bool p4_sdio_link_send_ctrl(uint16_t ctrl_id, float value)
  {
      if (ctrl_id >= 64) return false;
      s_dirty_ctrl_val[ctrl_id] = value;
      __atomic_fetch_or(&s_dirty_ctrl_mask, (1ULL << ctrl_id), __ATOMIC_RELEASE);
      return true;
  }
  ```
  - **Every control with `id >= 64` is silently discarded!** That breaks **100% of P4-NOVA controls (`114`, `300..347`)** and **100% of Layer 2 FM1 controls** — MIDI knobs change audio on P4, but the WebUI never receives a single `ctrl` update.
- **Optimization:**
  - Index the dirty coalescing table by **registry slot index (`0 .. P4_MAX_CONTROLS - 1`, i.e., `uint64_t mask[2]` covering up to 128 controls)** inside `p4_controls.c` (or store `(uint16_t ctrl_id, float value)` indexed by slot in `p4_sdio_link.c`). Arbitrary 16-bit `ctrl_id` values (`0..65535`) will then sync cleanly in O(1) without any ID range restriction.

### K2. `[CRITICAL BUG]` C6 `SDIO_TX_BUFS = 4` Without Mutex Silently Drops WebUI Knob, Button & WebMIDI Packets
- **Where:**
  - `firmware/c6-radio/main/main.c:124-156, 391-428`
  - `webui/src/main.ts:624-631` (unthrottled WebMIDI CC)
- **What happens:**
  - C6 -> P4 SDIO TX has only **4 buffer slots** (`SDIO_TX_BUFS = 4`) and **`sdio_send_frame()` has NO mutex**, even though it is called concurrently from `httpd` (`ws_handler`, `slots_switch`, `ota_p4`) and `sdio_slave_rx_task` (Wi-Fi log).
  - When P4's `sdio_link_task` is busy transmitting display stripes (or stalled for 20–100 ms on C6's full TCP buffer), any burst of >4 WebUI packets (e.g., dragging a knob + touch pad, clicking buttons, or twisting a WebMIDI CC knob with zero throttling) overflows the 4 slots and **`sdio_send_frame()` silently returns `false`, dropping the final knob value, button release, or `NOTE_OFF`!**
- **Optimization:**
  1. Protect `sdio_send_frame()` with a dedicated FreeRTOS mutex (`s_sdio_tx_mux`), increase `SDIO_TX_BUFS` from `4` to `16` (using a compact `512`-byte TX buffer size for C6 -> P4 control traffic, or a 16-slot ring for small control frames + dedicated OTA buffer).
  2. Coalesce outbound `CTRL_SET` updates on C6 by `ctrl_id` if the TX queue already has a pending `CTRL_SET` for the same control — **guaranteeing the final knob value is NEVER dropped**, while keeping `KEY_EVENT` (note on/off) and button edges in a lossless FIFO!
  3. Add the same 30 Hz coalescing throttle to WebMIDI CC (`cmd === 0xb0`) in `webui/src/main.ts:624-631`.

### K3. `[CRITICAL BUG]` Unbatched Per-Control SDIO + JSON WebSocket Floods (Breaks Preset Loads & Multi-Knob Twists)
- **Where:**
  - `sdk/layer1/net/p4_sdio_link.c:491-503`
  - `firmware/c6-radio/main/main.c:201-207`
  - `sdk/layer1/storage/p4_storage.c:121`
- **What happens:**
  - On P4, each dirty control sends a **separate SDIO packet** (`sdio_send_packet(P4_LINK_MSG_CTRL_SET, ...)`). On C6, each becomes a **separate JSON string** `{"type":"ctrl","id":%u,"v":%.3f}` and a **separate `ws_broadcast()` TCP send**.
  - Twisting 2–4 knobs on a MIDI controller, dragging an XY touch pad, running automation, or loading a preset (`p4_storage.c:121` updates 16–32 controls at once) blasts **16–32 back-to-back 4 KB SDIO packets** into C6's 14-slot RX ring -> overflows SDIO -> blocks `sdio_link_task` -> triggers C6 reset!
- **Optimization:**
  - Add a **batched binary message** `P4_LINK_MSG_CTRL_BATCH = 0x0F`:
    - Wire format: `[count:u16]` followed by `count × { uint16_t ctrl_id; float value; }` (6 bytes/control -> 32 controls = **194 bytes total in ONE single SDIO packet!**).
  - Forward `P4_LINK_MSG_CTRL_BATCH` directly as **ONE binary WebSocket frame** (`0x0F + payload`) from C6 to browser — eliminating `snprintf` on C6, `JSON.parse` on browser, and cutting multi-knob/preset-load packet count by **16×–32×**!

### K4. `[CRITICAL BUG]` WebUI Has No Active-Drag Lock / Echo Suppression -> Knob Fighting & Jumping
- **Where:**
  - `webui/src/main.ts:328-389, 569`
  - `firmware/p4-base/main/main.c:25-27` (redundant `p4_sdio_link_send_ctrl` call!)
- **What happens:**
  - `p4_controls.c:196-198` already syncs `HARDWARE` and `USB_MIDI` changes to SDIO, and `firmware/p4-base/main/main.c:25-27` calls `p4_sdio_link_send_ctrl()` a second time (including for `P4_CTRL_SRC_INTERNAL`).
  - In `webui/src/main.ts`, `buildKnob()` and `buildSlider()` have **no active-interaction guard** and **no post-release cooldown** (e.g., 150 ms). If a jittery hardware pot, automation lane, or delayed feedback packet arrives while the user is dragging a virtual knob, `ctrlUpdaters.get(msg.id)(msg.v)` immediately overwrites `val` mid-drag, fighting `dragStartVal + dy / 140` and causing violent visual snapping!
- **Optimization:**
  1. Remove the duplicate `p4_sdio_link_send_ctrl()` in `firmware/p4-base/main/main.c:25-27` — make `p4_controls.c` the single source of truth for bidirectional sync (and sync `P4_CTRL_SRC_INTERNAL` when explicitly requested, e.g. preset load, via a single batch flag).
  2. In `webui/src/main.ts`, track `activeDragCtrls = new Set<number>()` + `localGraceUntil = new Map<number, number>()` (e.g., `150 ms` after the last local pointer/wheel input). Ignore remote `ctrl` echoes for a control while actively dragged or within its grace window, and reconcile once idle if needed.

### K5. `[CRITICAL BUG]` WebUI 33 ms Coalescing Throttle Corrupts Buttons, Pads & Relative Encoders
- **Where:** `webui/src/main.ts:199-215, 421-484`
- **What happens:**
  - `sendCtrl()` coalesces **all** control types into `ctrlPendingVals.set(ctrlId, value)` with a 33 ms timer.
  - **Fast button/pad tap (< 33 ms):** `pointerdown` sends `1.0`, `pointerup` schedules `0.0`; a rapid second press overwrites `0.0` with `1.0` -> **stuck button or missed trigger**.
  - **Relative encoders (`buildEncoder`, lines 460–480):** Each click calls `sendCtrl(c.id, delta)`. Multiple wheel/drag steps within 33 ms **overwrite** the previous `delta` instead of summing them (`+1`, `+1`, `+1` becomes a single `+1`), making virtual encoders feel sluggish and erratic.
- **Optimization:**
  - Split outbound control dispatch into 3 explicit behaviors:
    1. **Continuous (`knob`, `slider`)**: 25–33 ms coalesced throttle **with guaranteed trailing-edge flush** on `pointerup`.
    2. **Discrete edge (`button`, `switch`, `pad`)**: **Immediate, unthrottled send** (never coalesced/overwritten).
    3. **Relative (`encoder`)**: **Accumulate deltas** (`pending = (pending ?? 0) + delta`) during the 20 ms window, then send the summed delta and clear.

### K6. `[HIGH]` Akai MPK Mini Mk4 & MIDI Surface Profile Erratic Jumps & CPU Churn
- **Where:**
  - `sdk/layer1/midi/profiles/akai_mpk_mini_mk4.c:14-56`
  - `sdk/layer1/midi/p4_midi_surface.c:55-68`
  - `sdk/layer1/controls/p4_controls.c:169-200`
- **What happens:**
  1. **Relative vs. Absolute CC mismatch:** `akai_mpk4_translate()` hardcodes `is_relative = false`. If the controller is in a DAW/Relative knob program (sending `1..3` CW / `127..125` CCW, or `65..67` / `63..61`), values jump erratically between `0%` and `100%` on every click.
  2. **Catch-all modulo aliasing:** Lines 40–49 map *any* CC `1..114` onto knobs `0..7` via `(id - 1) & 7`. Stray CCs (Bank Select, Expression, RPN/NRPN, All Sound Off) hijack random synth knobs.
  3. **No change deadband in `p4_ctrl_set_value()`:** Repeated identical CC values (or 1-LSB pot jitter) unconditionally post DSP events, fire callbacks, and re-dirty the SDIO sync mask.
  4. **Per-packet profile lookup:** `resolve_active_profile()` copies `p4_usb_midi_status_t` (including its 48-byte device name string) and loops all profiles on *every single incoming MIDI message* inside the USB-MIDI host callback.
- **Optimization:**
  1. Add explicit **absolute vs. relative encoder detection/config** in controller profiles (and remove the catch-all `(id - 1) & 7` wildcard aliasing; only map known knob CC banks or MIDI-Learn bindings).
  2. In `p4_ctrl_set_value()`, skip redundant DSP/SDIO updates for continuous controls when `fabsf(value - slot->value) < 1e-4f` (exact duplicate suppression; keep `0.0f` and `1.0f` endpoints exact).
  3. Cache `s_active_profile` in `p4_midi_surface.c` whenever `(connected, vid, pid)` changes rather than scanning on every MIDI packet.

### K7. `[MEDIUM]` Stale Boot-Time Schema Cache Causes Knob Jump & Full DOM Rebuild on Reconnect
- **Where:**
  - `firmware/c6-radio/main/main.c:208-212, 396-402`
  - `webui/src/main.ts:496-532, 566-570`
- **What happens:**
  - C6 caches `s_schema_json` once at boot (`main.c:209`) with initial default knob values. On browser connect (`PING`), C6 immediately sends that **stale** cached schema (`main.c:398`) AND forwards `PING` to P4, which sends a **second** fresh `SCHEMA` milliseconds later.
  - `webui/src/main.ts:498` executes `controlsEl.innerHTML = ''` on every `schema` message — rebuilding the entire control DOM twice and briefly snapping every knob to stale boot defaults.
- **Optimization:**
  - Either let C6 **not** replay stale `s_schema_json` when P4 is online (wait for P4's authoritative `SCHEMA` + `CTRL_BATCH` snapshot), or update values in place (`ctrlUpdaters`) when an incoming schema has identical control IDs instead of nuking and rebuilding the DOM.

---

## Part 3 — Prioritized Implementation Roadmap & Expected Gains

| Phase | Target | Concrete Changes | Expected Impact |
| :--- | :--- | :--- | :--- |
| **Phase 1** *(Immediate bugfixes)* | `p4_sdio_link.c`, `p4_controls.c`, `c6-radio/main.c`, `c6-radio/sdkconfig.defaults`, `webui/src/main.ts` | Fix `ctrl_id >= 64` cutoff (slot-indexed 128-bit dirty mask); add `P4_LINK_MSG_CTRL_BATCH` binary sync; raise C6 `TCP_SND_BUF=32768` & `FREERTOS_HZ=1000`; add `s_sdio_tx_mux` + `SDIO_TX_BUFS=16` with ctrl coalescing; add WebUI drag-lock + unthrottled button edges + encoder delta accumulation. | **100% of P4-NOVA / FM1 / Studio knobs sync reliably** with `< 20 ms` latency, zero dropped final values, zero knob fighting, zero SDIO/C6 resets on preset load. |
| **Phase 2** *(Display smoothness)* | `p4_display.c`, `p4_sdio_link.c`, `c6-radio/main.c`, `webui/src/main.ts` | Add PSRAM double-buffer (`s_draw_fb` / `s_tx_fb`) + explicit end-of-frame `p4_display_present()` notification; add `P4_FB_FLAG_FRAME_END` + multi-rect packing + remove double PSRAM hash & 4 KB copy; add C6 drop-oldest display queue + non-blocking socket guard + `CLIENT_COUNT` notification. | **Steady 25–30 FPS tear-free Virtual Display**, zero flicker/wiping, zero Wi-Fi backpressure stalls, 0% wasted Core 0 CPU when no browser is open. |
| **Phase 3** *(MIDI polish & bandwidth)* | `akai_mpk_mini_mk4.c`, `p4_midi_surface.c`, `p4_display.c` | Cache active MIDI profile; add relative-encoder support & remove catch-all CC modulo aliasing; add tile-level dirty rects (`x, w` preserved) and optional 20 MHz SDIO auto-negotiation. | Zero erratic MIDI knob jumps, 50–85% less display bandwidth on partial UI updates. |

---

## Verification Checklist (Post-Implementation)

1. **P4-NOVA & Layer 2 FM1 Knob Sync:** Twist MIDI CCs mapped to `NOVA_CTRL_CUTOFF (332)`, `NOVA_CTRL_RESO (333)`, `NOVA_CTRL_VOLUME (114)` -> verify smooth 30 Hz live movement on WebUI with `< 30 ms` lag.
2. **Simultaneous Multi-Knob + Preset Load Stress:** Twist 4 MIDI knobs at once and trigger SD preset load (32 controls) while oscilloscope runs -> verify **0 SDIO errors, 0 C6 reboots, 0 audio xruns**.
3. **WebUI Drag vs. MIDI Conflict:** Drag a virtual knob smoothly in browser, release, and immediately twist the matching MIDI knob -> verify zero snapping/fighting and exact final value agreement.
4. **Rapid Button & Encoder Test:** Rapid-tap `PLAY`/`REC` (`< 30 ms`) and spin virtual encoders rapidly -> verify zero stuck states and every detent counted.
5. **Slow/Backgrounded Tab Test:** Open 2 browser tabs, throttle/background one tab -> verify the active tab maintains smooth 25–30 FPS Virtual Display and instant knob responsiveness.
