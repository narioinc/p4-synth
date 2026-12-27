#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdatomic.h>
#include <dirent.h>
#include <sys/stat.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_heap_caps.h"
#include "esp_vfs_fat.h"
#include "driver/sdmmc_host.h"
#include "sdmmc_cmd.h"
#include "sd_pwr_ctrl_by_on_chip_ldo.h"

static const char *TAG = "p4_sdcard";

/* Waveshare ESP32-P4-WIFI6-DEV-KIT (Rev 1.2) SDMMC Slot 0 microSD pins */
#define P4_SD_PIN_CLK  43
#define P4_SD_PIN_CMD  44
#define P4_SD_PIN_D0   39
#define P4_SD_PIN_D1   40
#define P4_SD_PIN_D2   41
#define P4_SD_PIN_D3   42

static sdmmc_card_t *s_card = NULL;
static sd_pwr_ctrl_handle_t s_ldo_handle = NULL;
static bool s_mounted = false;
static uint32_t s_total_mb = 0;
static uint32_t s_free_mb = 0;
static uint16_t s_sample_cnt = 0;
static uint16_t s_drum_cnt = 0;

/* ============================================================================
 * Lock-Free PSRAM Stereo Tape Recorder (Core 1 Producer -> Core 0 SD Writer)
 * ============================================================================ */
#define TAPE_RING_FRAMES (131072U) /* 131072 stereo int16 frames = 512 KB (~2.73 s buffer!) */
#define TAPE_RING_MASK   (TAPE_RING_FRAMES - 1U)

static int16_t *s_tape_ring = NULL; /* interleaved L,R in PSRAM */
static atomic_uint_fast32_t s_tape_w = 0;
static atomic_uint_fast32_t s_tape_r = 0;
static atomic_bool s_tape_active = false;
static atomic_bool s_tape_stop_req = false;
static uint32_t s_tape_sr = 48000;
static uint32_t s_tape_bytes = 0;
static char s_tape_fname[48] = {0};
static TaskHandle_t s_tape_task = NULL;

static void write_wav_header(FILE *f, uint32_t sample_rate, uint32_t data_bytes)
{
    uint8_t h[44];
    uint32_t file_sz = 36u + data_bytes;
    uint32_t byte_rate = sample_rate * 4u; /* 16-bit stereo */
    memcpy(h + 0,  "RIFF", 4);
    memcpy(h + 4,  &file_sz, 4);
    memcpy(h + 8,  "WAVEfmt ", 8);
    uint32_t fmt_sz = 16; uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
    memcpy(h + 16, &fmt_sz, 4);
    memcpy(h + 20, &fmt, 2);
    memcpy(h + 22, &ch, 2);
    memcpy(h + 24, &sample_rate, 4);
    memcpy(h + 28, &byte_rate, 4);
    memcpy(h + 32, &align, 2);
    memcpy(h + 34, &bits, 2);
    memcpy(h + 36, "data", 4);
    memcpy(h + 40, &data_bytes, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
}

static void tape_writer_task(void *arg)
{
    (void)arg;
    static EXT_RAM_BSS_ATTR int16_t chunk[4096 * 2]; /* 16 KB staging in PSRAM (frees 16 KB internal DRAM) */
    uint8_t *dma_sec = (uint8_t *)heap_caps_aligned_alloc(64, 512, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

    while (1) {
        if (!atomic_load_explicit(&s_tape_active, memory_order_acquire)) {
            vTaskDelay(pdMS_TO_TICKS(50));
            continue;
        }

        /* Find next unused jam_XXX.wav filename */
        char fullpath[96];
        for (int idx = 1; idx <= 999; idx++) {
            snprintf(s_tape_fname, sizeof(s_tape_fname), "jam_%03d.wav", idx);
            snprintf(fullpath, sizeof(fullpath), P4_SD_MOUNT_POINT "/recordings/%s", s_tape_fname);
            struct stat st;
            if (stat(fullpath, &st) != 0) break;
        }

        FILE *f = fopen(fullpath, "wb");
        if (!f) {
            ESP_LOGE(TAG, "Failed to open %s for tape recording", fullpath);
            atomic_store_explicit(&s_tape_active, false, memory_order_release);
            continue;
        }
        if (dma_sec) setvbuf(f, NULL, _IONBF, 0);

        s_tape_bytes = 0;
        write_wav_header(f, s_tape_sr, 0);
        ESP_LOGI(TAG, "Tape recording started -> %s (%lu Hz stereo 16-bit)", fullpath, (unsigned long)s_tape_sr);

        while (1) {
            uint32_t w = atomic_load_explicit(&s_tape_w, memory_order_acquire);
            uint32_t r = atomic_load_explicit(&s_tape_r, memory_order_relaxed);
            uint32_t avail = w - r;
            bool stopping = atomic_load_explicit(&s_tape_stop_req, memory_order_acquire);

            if (avail >= 2048u || (stopping && avail > 0)) {
                uint32_t take = avail > 4096u ? 4096u : avail;
                for (uint32_t i = 0; i < take; i++) {
                    uint32_t idx = (r + i) & TAPE_RING_MASK;
                    chunk[i * 2u]     = s_tape_ring[idx * 2u];
                    chunk[i * 2u + 1] = s_tape_ring[idx * 2u + 1];
                }
                atomic_store_explicit(&s_tape_r, r + take, memory_order_release);
                const uint8_t *src = (const uint8_t *)chunk;
                size_t total_b = (size_t)take * 4u;
                size_t written_b = 0;
                if (dma_sec) {
                    while (written_b < total_b) {
                        size_t step = total_b - written_b;
                        if (step > 512u) step = 512u;
                        memcpy(dma_sec, src + written_b, step);
                        size_t wr = fwrite(dma_sec, 1, step, f);
                        if (wr == 0) break;
                        written_b += wr;
                    }
                } else {
                    written_b = fwrite(src, 1, total_b, f);
                }
                s_tape_bytes += (uint32_t)written_b;
            } else if (stopping) {
                break;
            } else {
                vTaskDelay(pdMS_TO_TICKS(10));
            }
        }

        write_wav_header(f, s_tape_sr, s_tape_bytes);
        fclose(f);
        ESP_LOGI(TAG, "Tape recording saved: %s (%lu bytes, %.1f s)",
                 fullpath, (unsigned long)s_tape_bytes, (float)s_tape_bytes / (float)(s_tape_sr * 4u));
        atomic_store_explicit(&s_tape_stop_req, false, memory_order_release);
        atomic_store_explicit(&s_tape_active, false, memory_order_release);
    }
}

void p4_sd_tape_push(const float *left, const float *right, size_t num_frames)
{
    if (!s_tape_ring || !atomic_load_explicit(&s_tape_active, memory_order_relaxed)) return;
    if (atomic_load_explicit(&s_tape_stop_req, memory_order_relaxed)) return;

    uint32_t w = atomic_load_explicit(&s_tape_w, memory_order_relaxed);
    uint32_t r = atomic_load_explicit(&s_tape_r, memory_order_acquire);
    uint32_t free_sp = TAPE_RING_FRAMES - (w - r);
    size_t put = (num_frames < free_sp) ? num_frames : free_sp;

    for (size_t i = 0; i < put; i++) {
        float l = left[i];  if (l > 1.0f) l = 1.0f; else if (l < -1.0f) l = -1.0f;
        float r_s = right[i]; if (r_s > 1.0f) r_s = 1.0f; else if (r_s < -1.0f) r_s = -1.0f;
        uint32_t idx = (w + i) & TAPE_RING_MASK;
        s_tape_ring[idx * 2u]     = (int16_t)(l * 32767.0f);
        s_tape_ring[idx * 2u + 1] = (int16_t)(r_s * 32767.0f);
    }
    atomic_store_explicit(&s_tape_w, w + (uint32_t)put, memory_order_release);
}

esp_err_t p4_sd_tape_start(uint32_t sample_rate)
{
    if (!s_mounted) return ESP_ERR_INVALID_STATE;
    if (atomic_load_explicit(&s_tape_active, memory_order_acquire)) return ESP_OK;

    if (!s_tape_ring) {
        s_tape_ring = (int16_t *)heap_caps_malloc(TAPE_RING_FRAMES * 2u * sizeof(int16_t),
                                                  MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_tape_ring) return ESP_ERR_NO_MEM;
    }
    if (!s_tape_task) {
        xTaskCreatePinnedToCore(tape_writer_task, "p4_sd_tape", 6144, NULL, 3, &s_tape_task, 0);
    }
    s_tape_sr = sample_rate ? sample_rate : 48000u;
    atomic_store_explicit(&s_tape_w, 0, memory_order_relaxed);
    atomic_store_explicit(&s_tape_r, 0, memory_order_relaxed);
    atomic_store_explicit(&s_tape_stop_req, false, memory_order_relaxed);
    atomic_store_explicit(&s_tape_active, true, memory_order_release);
    return ESP_OK;
}

esp_err_t p4_sd_tape_stop(void)
{
    if (!atomic_load_explicit(&s_tape_active, memory_order_acquire)) return ESP_OK;
    atomic_store_explicit(&s_tape_stop_req, true, memory_order_release);
    return ESP_OK;
}

bool p4_sd_tape_is_recording(void)
{
    return atomic_load_explicit(&s_tape_active, memory_order_relaxed) &&
           !atomic_load_explicit(&s_tape_stop_req, memory_order_relaxed);
}

/* ============================================================================
 * SD Card Mount (SDMMC Slot 0 + On-Chip LDO4) & Auto-Scaffolding
 * ============================================================================ */
static void scaffold_directories(void)
{
    mkdir(P4_SD_MOUNT_POINT "/firmwares",  0775);
    mkdir(P4_SD_MOUNT_POINT "/samples",    0775);
    mkdir(P4_SD_MOUNT_POINT "/drums",      0775);
    mkdir(P4_SD_MOUNT_POINT "/projects",   0775);
    mkdir(P4_SD_MOUNT_POINT "/recordings", 0775);

    const char *readme = P4_SD_MOUNT_POINT "/README.txt";
    struct stat st;
    if (stat(readme, &st) != 0) {
        FILE *f = fopen(readme, "w");
        if (f) {
            fprintf(f,
                "P4-1 SYNTH (P4-NOVA) microSD Card Directory Layout\n"
                "==================================================\n"
                "/firmwares/  - Drop ESP32-P4 synth .bin files here to boot via hidden sd_slot (ota_3)\n"
                "/samples/    - Drop 16-bit PCM .WAV files here to play chromatically on Track 3 (SAMPLER)\n"
                "/drums/      - Drop 16-bit PCM .WAV drum one-shots here (sorted alphabetically to pads 1..8)\n"
                "/projects/   - Saved P4-NOVA 4-track song/preset slots (slot_1.p4p .. slot_8.p4p)\n"
                "/recordings/ - Lossless 48 kHz 16-bit Stereo WAV live jam recordings (jam_001.wav ...)\n");
            fclose(f);
        }
    }
}

esp_err_t p4_sd_init(void)
{
    if (s_mounted) return ESP_OK;

    /* Power SDMMC Slot 0 IO rail via ESP32-P4 on-chip LDO channel 4 */
    sd_pwr_ctrl_ldo_config_t ldo_cfg = { .ldo_chan_id = 4 };
    esp_err_t err = sd_pwr_ctrl_new_on_chip_ldo(&ldo_cfg, &s_ldo_handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "SD LDO4 init warning (%s) — continuing", esp_err_to_name(err));
    }

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_0;
    host.flags = SDMMC_HOST_FLAG_1BIT | SDMMC_HOST_FLAG_ALLOC_ALIGNED_BUF;
    host.max_freq_khz = 10000; /* 10 MHz 1-bit (1.25 MB/s): zero CRC errors on 64 GB SDXC + Slot 1 SDIO */
    host.pwr_ctrl_handle = s_ldo_handle;

    sdmmc_slot_config_t slot_cfg = SDMMC_SLOT_CONFIG_DEFAULT();
    slot_cfg.width = 1;
    slot_cfg.clk = P4_SD_PIN_CLK;
    slot_cfg.cmd = P4_SD_PIN_CMD;
    slot_cfg.d0  = P4_SD_PIN_D0;
    slot_cfg.d1  = P4_SD_PIN_D1;
    slot_cfg.d2  = P4_SD_PIN_D2;
    slot_cfg.d3  = P4_SD_PIN_D3;
    slot_cfg.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    esp_vfs_fat_sdmmc_mount_config_t mount_cfg = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    err = esp_vfs_fat_sdmmc_mount(P4_SD_MOUNT_POINT, &host, &slot_cfg, &mount_cfg, &s_card);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "No microSD card mounted on Slot 0 (%s) — running with built-in wavetables & RAM",
                 esp_err_to_name(err));
        s_mounted = false;
        return ESP_ERR_NOT_FOUND;
    }

    s_mounted = true;
    s_total_mb = (uint32_t)(((uint64_t)s_card->csd.capacity * (uint64_t)s_card->csd.sector_size) / (1024ULL * 1024ULL));
    uint64_t total_b = 0, free_b = 0;
    if (esp_vfs_fat_info(P4_SD_MOUNT_POINT, &total_b, &free_b) == ESP_OK) {
        s_free_mb = (uint32_t)(free_b / (1024ULL * 1024ULL));
    }
    ESP_LOGI(TAG, "microSD mounted at %s: %lu MB total, %lu MB free",
             P4_SD_MOUNT_POINT, (unsigned long)s_total_mb, (unsigned long)s_free_mb);
    scaffold_directories();
    return ESP_OK;
}

void p4_sd_get_status(p4_sd_status_t *out)
{
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->mounted = s_mounted;
    out->total_mb = s_total_mb;
    out->free_mb = s_free_mb;
    out->sample_count = s_sample_cnt;
    out->drum_count = s_drum_cnt;
    out->tape_recording = p4_sd_tape_is_recording();
    out->tape_bytes_written = s_tape_bytes;
    out->tape_seconds = (s_tape_sr > 0) ? (s_tape_bytes / (s_tape_sr * 4u)) : 0;
    snprintf(out->tape_filename, sizeof(out->tape_filename), "%s", s_tape_fname);
}

/* ============================================================================
 * 16-bit PCM WAV Loader into 32 MB PSRAM
 * ============================================================================ */
static bool load_wav_file(const char *path, const char *display_name, p4_wav_sample_t *out, size_t max_bytes)
{
    FILE *f = fopen(path, "rb");
    if (!f) return false;

    uint8_t riff[12];
    if (fread(riff, 1, 12, f) != 12 || memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0) {
        fclose(f);
        return false;
    }

    uint16_t audio_fmt = 0, channels = 0, bits = 0;
    uint32_t sr = 48000, data_size = 0;
    long data_pos = -1;

    while (!feof(f)) {
        uint8_t chdr[8];
        if (fread(chdr, 1, 8, f) != 8) break;
        uint32_t csize = 0;
        memcpy(&csize, chdr + 4, 4);
        if (memcmp(chdr, "fmt ", 4) == 0 && csize >= 16) {
            uint8_t fmt[16];
            if (fread(fmt, 1, 16, f) != 16) break;
            memcpy(&audio_fmt, fmt + 0, 2);
            memcpy(&channels,  fmt + 2, 2);
            memcpy(&sr,        fmt + 4, 4);
            memcpy(&bits,      fmt + 14, 2);
            if (csize > 16) fseek(f, (long)(csize - 16), SEEK_CUR);
        } else if (memcmp(chdr, "data", 4) == 0) {
            data_pos = ftell(f);
            data_size = csize;
            break;
        } else {
            fseek(f, (long)((csize + 1u) & ~1u), SEEK_CUR);
        }
    }

    if (audio_fmt != 1 || (channels != 1 && channels != 2) || bits != 16 || data_pos < 0 || data_size == 0) {
        fclose(f);
        return false;
    }

    if (data_size > max_bytes) data_size = (uint32_t)max_bytes;
    uint32_t frame_bytes = channels * 2u;
    uint32_t nframes = data_size / frame_bytes;
    if (nframes == 0) { fclose(f); return false; }

    float *pcm = (float *)heap_caps_malloc(nframes * sizeof(float), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!pcm) { fclose(f); return false; }

    fseek(f, data_pos, SEEK_SET);
    static int16_t rbuf[1024];
    uint32_t done = 0;
    const float inv = 1.0f / 32768.0f;
    while (done < nframes) {
        uint32_t batch = (nframes - done);
        uint32_t max_b = 1024u / channels;
        if (batch > max_b) batch = max_b;
        size_t rd = fread(rbuf, frame_bytes, batch, f);
        if (rd == 0) break;
        if (channels == 1) {
            for (size_t i = 0; i < rd; i++) pcm[done + i] = (float)rbuf[i] * inv;
        } else {
            for (size_t i = 0; i < rd; i++) pcm[done + i] = 0.5f * ((float)rbuf[i * 2u] + (float)rbuf[i * 2u + 1u]) * inv;
        }
        done += (uint32_t)rd;
    }
    fclose(f);

    snprintf(out->name, sizeof(out->name), "%.*s", P4_SD_MAX_NAME - 1, display_name);
    out->pcm = pcm;
    out->num_frames = done;
    out->sample_rate = sr;
    out->loaded = (done > 0);
    ESP_LOGI(TAG, "Loaded WAV '%s' (%lu frames @ %lu Hz) into PSRAM", out->name, (unsigned long)done, (unsigned long)sr);
    return out->loaded;
}

int p4_sd_scan_wav_dir(const char *dir_path, p4_wav_sample_t *out_arr, int max_out, size_t max_bytes_per_file)
{
    if (!s_mounted || !dir_path || !out_arr || max_out <= 0) return 0;
    DIR *d = opendir(dir_path);
    if (!d) return 0;

    int count = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL && count < max_out) {
        if (ent->d_name[0] == '.') continue;
        size_t nlen = strlen(ent->d_name);
        if (nlen < 5 || strcasecmp(ent->d_name + nlen - 4, ".wav") != 0) continue;
        char full[256];
        snprintf(full, sizeof(full), "%s/%s", dir_path, ent->d_name);
        if (load_wav_file(full, ent->d_name, &out_arr[count], max_bytes_per_file)) {
            count++;
        }
    }
    closedir(d);

    if (strstr(dir_path, "samples")) s_sample_cnt = (uint16_t)count;
    if (strstr(dir_path, "drums"))   s_drum_cnt   = (uint16_t)count;
    return count;
}

esp_err_t p4_sd_save_blob(const char *rel_path, const void *data, size_t len)
{
    if (!s_mounted || !rel_path || !data || len == 0) return ESP_ERR_INVALID_STATE;
    char full[128];
    snprintf(full, sizeof(full), P4_SD_MOUNT_POINT "/%s", rel_path);
    FILE *f = fopen(full, "wb");
    if (!f) return ESP_FAIL;
    size_t wr = fwrite(data, 1, len, f);
    fclose(f);
    return (wr == len) ? ESP_OK : ESP_FAIL;
}

esp_err_t p4_sd_load_blob(const char *rel_path, void *data, size_t max_len, size_t *out_len)
{
    if (!s_mounted || !rel_path || !data || max_len == 0) return ESP_ERR_INVALID_STATE;
    char full[128];
    snprintf(full, sizeof(full), P4_SD_MOUNT_POINT "/%s", rel_path);
    FILE *f = fopen(full, "rb");
    if (!f) return ESP_ERR_NOT_FOUND;
    size_t rd = fread(data, 1, max_len, f);
    fclose(f);
    if (out_len) *out_len = rd;
    return (rd > 0) ? ESP_OK : ESP_FAIL;
}
