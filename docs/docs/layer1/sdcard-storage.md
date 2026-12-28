---
sidebar_position: 10
title: microSD Storage & Tape Recorder (p4_sdcard.h)
---

# microSD Storage & Direct-to-SD Tape Recorder (`p4_sdcard.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_sdcard.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_sdcard.h)  
**Source**: [`sdk/layer1/storage/p4_sdcard.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/storage/p4_sdcard.c)

`p4_sdcard.h` mounts the Waveshare ESP32-P4-WIFI6-DEV-KIT microSD slot on **4-bit SDMMC Slot 0** (`D0–D3 = GPIO39–42`, `CLK = GPIO43`, `CMD = GPIO44`, powered by on-chip **LDO4**), auto-scaffolds `/sdcard/samples`, `/sdcard/drums`, `/sdcard/projects`, and `/sdcard/recordings`, loads 16-bit PCM WAV files directly into **32 MB PSRAM**, and records lossless **48 kHz 16-bit Stereo WAV** master stems lock-free from Core 1.

---

## Function-Level API Reference

### `p4_sd_init()` & `p4_sd_get_status()`
```c
esp_err_t p4_sd_init(void);
void      p4_sd_get_status(p4_sd_status_t *out);
```

| Parameter | Type & Range | Hardware / Logical Need |
| :--- | :--- | :--- |
| `out` | `p4_sd_status_t *` | Populates `mounted`, `total_mb`, `free_mb`, `sample_count`, `drum_count`, `tape_recording`, `tape_seconds`, `tape_bytes_written`, and `tape_filename`. `p4_sd_init()` is non-fatal (`ESP_ERR_NOT_FOUND`) when no card is inserted so synths always boot cleanly. |

---

### `p4_sd_scan_wav_dir()`
```c
int p4_sd_scan_wav_dir(
    const char *dir_path,
    p4_wav_sample_t *out_arr,
    int max_out,
    size_t max_bytes_per_file
);
```

| Parameter | Type & Range | DSP / Mathematical / Logical Need |
| :--- | :--- | :--- |
| `dir_path` | `const char *` (e.g. `"/sdcard/samples"`) | Directory scanned for `.wav` / `.WAV` RIFF PCM files. |
| `out_arr` | `p4_wav_sample_t *` | Caller-allocated array receiving `name`, PSRAM `float *pcm` pointer (normalized `[-1.0, +1.0]` by dividing int16 samples by `32768.0f`, averaging stereo pairs to mono), `num_frames`, `sample_rate`, and `loaded`. Pre-converting to float32 at load time eliminates int16→float conversion inside Core 1's hot interpolation loop. |
| `max_out` | `int` (`1..P4_SD_MAX_SAMPLES`) | Upper bound on loaded samples to cap PSRAM consumption. |
| `max_bytes_per_file` | `size_t` (e.g. `4 * 1024 * 1024`) | Per-file byte cap guarding against accidentally loading a 100 MB recording into 32 MB PSRAM. |

- **Returns**: Number of WAV files successfully decoded into PSRAM (`0..max_out`).

---

### `p4_sd_save_blob()` & `p4_sd_load_blob()`
```c
esp_err_t p4_sd_save_blob(const char *rel_path, const void *data, size_t len);
esp_err_t p4_sd_load_blob(const char *rel_path, void *data, size_t max_len, size_t *out_len);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `rel_path` | `const char *` (e.g. `"projects/slot_01.bin"`) | Path relative to `/sdcard/` so firmware never hardcodes mount points. |
| `data` / `len` / `max_len` | `void *`, `size_t` | Raw project/patch struct or JSON buffer to persist or restore safely bounded by `max_len`. |
| `out_len` | `size_t *` (optional) | Receives actual byte count read from microSD so firmware can validate versioned struct sizes. |

---

### Direct-to-SD Tape Recorder (`p4_sd_tape_*`)
```c
esp_err_t p4_sd_tape_start(uint32_t sample_rate);
esp_err_t p4_sd_tape_stop(void);
bool      p4_sd_tape_is_recording(void);
void      p4_sd_tape_push(const float *left, const float *right, size_t num_frames);
```

| Parameter | Type & Range | DSP / Real-Time Need |
| :--- | :--- | :--- |
| `sample_rate` | `uint32_t` (`48000` or `44100`) | Written into the RIFF/WAVE header of `/sdcard/recordings/jam_XXX.wav` (`16-bit stereo`, `byte_rate = sample_rate * 4`). |
| `left`, `right`, `num_frames` | `const float *`, `size_t` | Called directly from Core 1's `render_cb`! Quantizes float32 `[-1.0, +1.0]` to interleaved `int16_t` (`× 32767.0f`) and writes lock-free into a **512 KB PSRAM ring buffer** (`~2.67 seconds` of jitter absorption at 48 kHz stereo). A low-priority Core 0 writer task flushes 16 KB blocks to FATFS so SD card write stalls (50–250 ms) **never** cause Core 1 audio xruns. `p4_sd_tape_stop()` drains remaining bytes and patches the final RIFF & `data` chunk sizes in the WAV header. |

---

## JSON Preset & Patch Bank Manager (`p4_storage.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_storage.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_storage.h)  
**Source**: [`sdk/layer1/storage/p4_storage.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/storage/p4_storage.c)

Automatically serializes and restores all registered `p4_controls` values as portable JSON files under `/sdcard/presets/<bank>/<name>.json`:

```c
esp_err_t p4_preset_save(const char *bank, const char *name);
esp_err_t p4_preset_load(const char *bank, const char *name);
size_t    p4_preset_list(const char *bank, p4_preset_entry_t *out_list, size_t max_entries);
esp_err_t p4_preset_delete(const char *bank, const char *name);
```

| Parameter | Type & Range | Logical Need |
| :--- | :--- | :--- |
| `bank` | `const char *` (e.g. `"p4-nova"`, `"fm8"`) | Subfolder under `/sdcard/presets/` isolating patches per synth firmware (`NULL` defaults to `"default"`). |
| `name` | `const char *` (max 31 chars, without `.json`) | Patch filename; `p4_preset_save()` writes `{"synth":"...","name":"...","params":{"<id>":<val>,...}}` and `p4_preset_load()` replays every parameter through `p4_ctrl_set_value(..., P4_CTRL_SRC_HARDWARE)` so both Core 1 DSP and the browser Web UI update simultaneously. |
| `out_list` / `max_entries` | `p4_preset_entry_t *`, `size_t` | Enumerates `.json` preset files in `bank` with stripped base names and byte sizes for preset browser menus. |

---

## Standardized Per-Synth Persistent Storage (`p4_synth_store.h`)

**Header**: [`sdk/layer1/include/p4synth/p4_synth_store.h`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/include/p4synth/p4_synth_store.h)  
**Source**: [`sdk/layer1/storage/p4_synth_store.c`](https://github.com/narioinc/p4-synth/blob/main/sdk/layer1/storage/p4_synth_store.c)

Provides every synth an isolated, crash-safe persistent namespace for **typed settings** (MIDI channel, last patch, voice mode, FX/module order arrays) and **versioned binary/structured preset slots** (`.p4s`):
- **Primary backend (microSD mounted)**: `/sdcard/synths/<synth_id>/settings.json` + `/sdcard/synths/<synth_id>/slots/<slot>.p4s`
- **Automatic fallback (no microSD)**: internal 2 MB `presets` **SPIFFS** partition (`/spiffs/<synth_id>_settings.json`), with **automatic oldest-file LRU eviction** (`p4_store_spiffs_prune()`) whenever free SPIFFS headroom drops below `len + 16 KB` (evicting `.bak` files and oldest other-synth files first while protecting the currently running synth!).
- **Power-loss safety**: every write uses atomic `.tmp` → `fsync` → `.bak` rotation → `rename` with CRC32 verification and automatic `.bak` recovery on boot.

```c
// 1. Open namespace on startup (loads settings.json or .bak into PSRAM cache)
p4_store_handle_t store = NULL;
p4_store_open("p4-mars8", &store);

// 2. Read typed settings with forward-compatible defaults
int32_t last_patch = p4_store_get_i32(store, "last_patch", 0);
uint8_t fx_order[4] = {0, 1, 2, 3};
p4_store_get_u8_array(store, "fx_order", fx_order, 4);

// 3. Update settings (non-blocking — 500 ms debounced Core 0 background flush!)
p4_store_set_i32(store, "last_patch", active_patch);
p4_store_set_u8_array(store, "fx_order", fx_order, 4);

// 4. Save / load versioned binary preset structs (immediate atomic write + CRC32)
p4_store_slot_save(store, "slot_1", 1, &my_patch, sizeof(my_patch));
p4_store_slot_load(store, "slot_1", 1, &my_patch, sizeof(my_patch), NULL);
```

---

## Memory, Compute & Real-Time Optimization Caveats

| Function Group | Core / Memory | Compute & Memory Caveat | Recommended Optimization |
| :--- | :--- | :--- | :--- |
| `p4_store_open()` / `set_*()` / `slot_save()` | **Core 0 only** (**PSRAM** KV cache + staging) | `p4_store_set_*()` returns in `< 2 µs` and coalesces writes in a Core 0 background task after `500 ms` idle; `p4_store_slot_save()` flushes synchronously (`20–100 ms`). Never call `p4_store_*` from Core 1! | Use `p4_store_set_*()` freely on UI/control changes; call `p4_store_commit()` only before explicit reboot. Automatic SPIFFS LRU pruning protects the active synth's primary files. |
| `p4_sd_init()` & `p4_sd_get_status()` | **Core 0 only** (SDMMC Slot 0 + LDO4) | `p4_sd_init()` blocks for `50–200 ms` during card mount/FATFS init; `p4_sd_get_status()` is fast once cached. | Call `p4_sd_init()` once at startup before `p4_audio_start()`. Never reuse `GPIO 39–44` (SDMMC Slot 0). |
| `p4_sd_scan_wav_dir()` | **Core 0 only** (**PSRAM**) | Converts 16-bit WAVs to `float32` (`2×` larger than int16 on disk!). Scanning an entire card without a tight `max_bytes_per_file` cap will exhaust `32 MB` PSRAM and break DSI framebuffers or OTA! | Always set `max_out` (`<= 16`) and `max_bytes_per_file` (`<= 1–2 MB` per sample); free old `pcm` pointers before rescanning. |
| `p4_sd_save_blob()` / `load_blob()` & `p4_preset_save/load/list/delete()` | **Core 0 only** (FATFS) | Synchronous FATFS writes can stall Core 0 for `20–200 ms` depending on SD card wear-leveling. Never call from Core 1 or inside a touch callback! | Trigger save/load from the Core 0 main loop (set a flag in touch/button callbacks) and show a UI toast (`"SAVED"`) once complete. |
| `p4_sd_tape_start()` / `stop()` vs `p4_sd_tape_push()` | `push` = **Core 1**; `start/stop` = **Core 0** (**512 KB PSRAM**) | `p4_sd_tape_push()` is lock-free & IRAM-safe, writing into a `512 KB` PSRAM ring (`2.67 s` jitter buffer). Never run heavy `p4_sd_scan_wav_dir()` or `p4_preset_save()` concurrently while tape recording is active, as SDMMC bus contention can overflow the 512 KB ring. | Use Class 10 / U1 FAT32 cards; always call `p4_sd_tape_stop()` before power-off or `p4_ota_reboot()` so the WAV header is finalized. |

