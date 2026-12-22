#include "p4synth/p4_recorder.h"
#include "p4synth/p4_sdcard.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <sys/stat.h>
#include "esp_heap_caps.h"
#include "esp_log.h"

static const char *TAG = "p4_recorder";

#define REC_RING_SAMPLES 131072u /* 131072 int16 samples = 256 KB PSRAM (~1.36 sec stereo @ 48 kHz) */
#define REC_RING_MASK    (REC_RING_SAMPLES - 1u)

static int16_t          *s_ring = NULL;
static volatile uint32_t s_wr = 0;
static volatile uint32_t s_rd = 0;
static volatile bool     s_recording = false;
static uint32_t          s_sr = 48000;
static uint32_t          s_data_bytes = 0;
static FILE             *s_file = NULL;

static inline int16_t f2i16(float x)
{
    if (!isfinite(x)) return 0;
    if (x > 1.0f) x = 1.0f;
    if (x < -1.0f) x = -1.0f;
    return (int16_t)(x * 32767.0f);
}

static void write_wav_header(FILE *f, uint32_t sr, uint32_t data_bytes)
{
    uint32_t riff_sz = 36u + data_bytes;
    uint32_t byte_rate = sr * 4u;
    uint8_t hdr[44] = {
        'R','I','F','F',
        (uint8_t)(riff_sz & 0xFF), (uint8_t)((riff_sz >> 8) & 0xFF), (uint8_t)((riff_sz >> 16) & 0xFF), (uint8_t)((riff_sz >> 24) & 0xFF),
        'W','A','V','E', 'f','m','t',' ', 16, 0, 0, 0,
        1, 0, 2, 0, /* PCM, 2 channels */
        (uint8_t)(sr & 0xFF), (uint8_t)((sr >> 8) & 0xFF), (uint8_t)((sr >> 16) & 0xFF), (uint8_t)((sr >> 24) & 0xFF),
        (uint8_t)(byte_rate & 0xFF), (uint8_t)((byte_rate >> 8) & 0xFF), (uint8_t)((byte_rate >> 16) & 0xFF), (uint8_t)((byte_rate >> 24) & 0xFF),
        4, 0, 16, 0, /* block align = 4, 16-bit */
        'd','a','t','a',
        (uint8_t)(data_bytes & 0xFF), (uint8_t)((data_bytes >> 8) & 0xFF), (uint8_t)((data_bytes >> 16) & 0xFF), (uint8_t)((data_bytes >> 24) & 0xFF),
    };
    fseek(f, 0, SEEK_SET);
    fwrite(hdr, 1, sizeof(hdr), f);
}

esp_err_t p4_recorder_init(uint32_t sample_rate)
{
    s_sr = sample_rate ? sample_rate : 48000u;
    if (!s_ring) {
        s_ring = (int16_t *)heap_caps_calloc(REC_RING_SAMPLES, sizeof(int16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_ring) return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t p4_recorder_start(const char *path_or_null)
{
    if (s_recording) return ESP_OK;
    if (!s_ring) {
        esp_err_t e = p4_recorder_init(s_sr);
        if (e != ESP_OK) return e;
    }
    p4_sd_status_t sd;
    p4_sd_get_status(&sd);
    if (!sd.mounted) return ESP_ERR_INVALID_STATE;

    struct stat st;
    if (stat(P4_SD_MOUNT_POINT "/recordings", &st) != 0) {
        mkdir(P4_SD_MOUNT_POINT "/recordings", 0755);
    }

    char path[128];
    if (path_or_null && path_or_null[0]) {
        snprintf(path, sizeof(path), "%s", path_or_null);
    } else {
        int idx = 1;
        for (; idx < 999; idx++) {
            snprintf(path, sizeof(path), P4_SD_MOUNT_POINT "/recordings/take_%03d.wav", idx);
            if (stat(path, &st) != 0) break;
        }
    }

    s_file = fopen(path, "wb");
    if (!s_file) return ESP_FAIL;
    s_data_bytes = 0;
    write_wav_header(s_file, s_sr, 0);
    s_wr = 0;
    s_rd = 0;
    s_recording = true;
    ESP_LOGI(TAG, "Recording stereo WAV -> %s", path);
    return ESP_OK;
}

void p4_recorder_push_block(const float *left, const float *right, size_t n)
{
    if (!s_recording || !s_ring || !left || !right) return;
    uint32_t wr = s_wr;
    for (size_t i = 0; i < n; i++) {
        uint32_t next2 = (wr + 2u) & REC_RING_MASK;
        if (next2 == s_rd) break; /* Drop gracefully if SD card stalls */
        s_ring[wr] = f2i16(left[i]);
        s_ring[(wr + 1u) & REC_RING_MASK] = f2i16(right[i]);
        wr = next2;
    }
    __atomic_store_n(&s_wr, wr, __ATOMIC_RELEASE);
}

void p4_recorder_service(void)
{
    if (!s_recording || !s_file || !s_ring) return;
    uint32_t wr = __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE);
    uint32_t rd = s_rd;
    if (wr == rd) return;

    uint32_t avail = (wr - rd) & REC_RING_MASK;
    if (avail < 2048u) return; /* Batch writes in >=4 KB chunks for fast SDMMC throughput */

    uint32_t first = REC_RING_SAMPLES - rd;
    if (first > avail) first = avail;
    if (first > 8192u) first = 8192u;

    size_t written = fwrite(&s_ring[rd], sizeof(int16_t), first, s_file);
    s_data_bytes += (uint32_t)(written * sizeof(int16_t));
    s_rd = (rd + (uint32_t)written) & REC_RING_MASK;
}

esp_err_t p4_recorder_stop(void)
{
    if (!s_recording) return ESP_OK;
    s_recording = false;

    /* Flush remaining samples */
    if (s_file && s_ring) {
        uint32_t wr = __atomic_load_n(&s_wr, __ATOMIC_ACQUIRE);
        while (s_rd != wr) {
            uint32_t avail = (wr - s_rd) & REC_RING_MASK;
            uint32_t first = REC_RING_SAMPLES - s_rd;
            if (first > avail) first = avail;
            size_t written = fwrite(&s_ring[s_rd], sizeof(int16_t), first, s_file);
            if (written == 0) break;
            s_data_bytes += (uint32_t)(written * sizeof(int16_t));
            s_rd = (s_rd + (uint32_t)written) & REC_RING_MASK;
        }
        write_wav_header(s_file, s_sr, s_data_bytes);
        fclose(s_file);
        s_file = NULL;
    }
    ESP_LOGI(TAG, "Stopped recording (%.2f sec, %lu bytes)",
             p4_recorder_elapsed_sec(), (unsigned long)s_data_bytes);
    return ESP_OK;
}

bool p4_recorder_is_recording(void) { return s_recording; }

float p4_recorder_elapsed_sec(void)
{
    return (s_sr > 0) ? ((float)s_data_bytes / (float)(s_sr * 4u)) : 0.0f;
}
