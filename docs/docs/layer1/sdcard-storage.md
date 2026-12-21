---
sidebar_position: 9
title: microSD Storage, WAV & Tape (p4_sdcard.h)
---

# microSD Storage, WAV Loader & Tape Recorder (`p4_sdcard.h`)

`p4_sdcard` unlocks the onboard microSD / TF card slot on the **Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2)** for **PSRAM WAV sample loading**, **persistent song/preset saving**, and **lock-free direct-to-SD 48 kHz stereo WAV recording**.

## Hardware Pinout (SDMMC Slot 0 + On-Chip LDO4)

Because ESP32-C6 Wi-Fi SDIO occupies SDMMC **Slot 1** (`GPIO14–19`), the microSD card uses **SDMMC Slot 0** completely independently:

| Signal | ESP32-P4 GPIO | Notes |
| :--- | :--- | :--- |
| `D0..D3` | `GPIO39, 40, 41, 42` | 4-bit High-Speed SDMMC |
| `CLK` / `CMD` | `GPIO43` / `GPIO44` | Internal pull-ups enabled |
| IO Rail Power | On-Chip **LDO Channel 4** | Configured via `sd_pwr_ctrl_new_on_chip_ldo()` |

## Auto-Scaffolded Directory Structure

When a FAT32 microSD card is mounted at `/sdcard`, `p4_sd_init()` automatically creates:

```text
/sdcard/
├── samples/      # Drop 16-bit PCM .WAV files -> loaded into 32 MB PSRAM
├── drums/        # Drop 16-bit PCM .WAV drum one-shots -> pads 1..8
├── projects/     # Binary song/preset slots (slot_1.p4p .. slot_8.p4p)
├── recordings/   # Lossless 48 kHz 16-bit Stereo WAV live jam recordings (jam_001.wav ...)
└── README.txt    # Auto-generated user guide
```

---

## Data Types

### `p4_wav_sample_t`
```c
typedef struct {
    char     name[P4_SD_MAX_NAME]; /* Filename (e.g. "pad_c4.wav") */
    float   *pcm;                  /* Normalized mono float32 (-1..+1) in 32 MB PSRAM */
    uint32_t num_frames;
    uint32_t sample_rate;
    bool     loaded;
} p4_wav_sample_t;
```

### `p4_sd_status_t`
```c
typedef struct {
    bool     mounted;
    uint32_t total_mb;
    uint32_t free_mb;
    uint16_t sample_count;
    uint16_t drum_count;
    bool     tape_recording;
    uint32_t tape_seconds;
    uint32_t tape_bytes_written;
    char     tape_filename[48];
} p4_sd_status_t;
```

---

## Function Reference

### `p4_sd_init()`
```c
esp_err_t p4_sd_init(void);
```
Powers LDO4, mounts FAT32 on SDMMC Slot 0 at `/sdcard`, and scaffolds the standard directories. **Non-fatal** if no card is inserted: returns `ESP_ERR_NOT_FOUND` so your synth continues running cleanly from RAM/PSRAM.

### `p4_sd_get_status()`
```c
void p4_sd_get_status(p4_sd_status_t *out);
```
Returns current mount state, free MB, loaded WAV counts, and live tape recorder progress.

### `p4_sd_scan_wav_dir()`
```c
int p4_sd_scan_wav_dir(const char *dir_path, p4_wav_sample_t *out_arr,
                       int max_out, size_t max_bytes_per_file);
```
Scans `dir_path` for 16-bit PCM mono/stereo `.wav` files, downmixes stereo to mono float32 (`-1.0..+1.0`), allocates each sample buffer in **32 MB PSRAM**, and returns the number of WAVs loaded.

### `p4_sd_save_blob()` / `p4_sd_load_blob()`
```c
esp_err_t p4_sd_save_blob(const char *rel_path, const void *data, size_t len);
esp_err_t p4_sd_load_blob(const char *rel_path, void *data, size_t max_len, size_t *out_len);
```
Reads or writes arbitrary binary project/preset structs relative to `/sdcard/` (e.g., `"projects/slot_1.p4p"`).

### Lock-Free Direct-to-SD Stereo WAV Tape Recorder
```c
esp_err_t p4_sd_tape_start(uint32_t sample_rate);
esp_err_t p4_sd_tape_stop(void);
bool      p4_sd_tape_is_recording(void);
void      p4_sd_tape_push(const float *left, const float *right, size_t num_frames);
```
- Call `p4_sd_tape_push(left, right, num_frames)` at the end of your **Core 1** audio callback. It is **100% lock-free** (atomic SPSC into a 512 KB PSRAM ring buffer = ~2.73 s jitter buffer).
- A low-priority **Core 0** task (`p4_sd_tape`) flushes 16 KB PCM blocks to `/sdcard/recordings/jam_XXX.wav` and patches the 44-byte RIFF WAV header cleanly when `p4_sd_tape_stop()` is called.
