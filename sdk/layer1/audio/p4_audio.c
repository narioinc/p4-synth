#include "p4synth/p4_audio.h"
#include "p4synth/p4synth.h"
#include "p4synth/p4_fastmath.h"
#include "es8311_codec.h"

#include <string.h>
#include <math.h>
#include <stdatomic.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2s_std.h"
#include "esp_cpu.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_attr.h"
#include "esp_dsp.h"

static const char *TAG = "p4_audio";

/* 16-byte aligned internal HP L2 SRAM work buffers for ESP-DSP PIE 128-bit SIMD */
static DRAM_ATTR __attribute__((aligned(16))) float s_left[P4_AUDIO_MAX_BLOCK_FRAMES];
static DRAM_ATTR __attribute__((aligned(16))) float s_right[P4_AUDIO_MAX_BLOCK_FRAMES];
static DRAM_ATTR __attribute__((aligned(16))) float s_in_left[P4_AUDIO_MAX_BLOCK_FRAMES];
static DRAM_ATTR __attribute__((aligned(16))) float s_in_right[P4_AUDIO_MAX_BLOCK_FRAMES];
static DRAM_ATTR __attribute__((aligned(16))) int32_t s_i2s_tx[P4_AUDIO_MAX_BLOCK_FRAMES * 2];
static DRAM_ATTR __attribute__((aligned(16))) int32_t s_i2s_rx[P4_AUDIO_MAX_BLOCK_FRAMES * 2];

static DRAM_ATTR p4_event_queue_t s_evt_queue;
static DRAM_ATTR p4_event_t s_block_events[64];

static i2s_chan_handle_t s_tx_chan = NULL;
static i2s_chan_handle_t s_rx_chan = NULL;
static TaskHandle_t s_audio_task = NULL;
static volatile bool s_running = false;

static p4_audio_config_t s_cfg;
static p4_audio_stats_t s_stats;
static volatile float s_master_gain = 1.8f;
static atomic_int_fast64_t s_block_start_us = 0;

/* IRAM-resident fast rational Padé tanh(x) — 8x faster than libm tanhf(), zero Flash stalls */
static inline float IRAM_ATTR fast_tanhf(float x)
{
    if (!isfinite(x)) return 0.0f;
    if (x > 3.0f)  return 1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

static void IRAM_ATTR audio_core1_task(void *arg)
{
    (void)arg;
    const size_t frames = s_cfg.block_frames;
    const size_t tx_bytes = frames * 2U * sizeof(int32_t);
    /* ESP32-P4 runs at 400 MHz; budget cycles per audio block */
    const float block_budget_cycles = (400000000.0f * (float)frames) / (float)s_cfg.sample_rate;
    const float scale_i32 = 2147483520.0f; /* Near INT32_MAX without overflow */

    /* Zipper-free smoothed master gain + 12 Hz stereo DC-blocking filter state */
    float sm_gain = s_master_gain;
    float dc_x_l = 0.0f, dc_y_l = 0.0f;
    float dc_x_r = 0.0f, dc_y_r = 0.0f;
    const float dc_r = 0.9984f; /* ~12 Hz HPF @ 48 kHz: eliminates DC thumps & asymmetric clipping pops */

    while (s_running) {
        atomic_store_explicit(&s_block_start_us, esp_timer_get_time(), memory_order_relaxed);
        uint32_t c_start = esp_cpu_get_cycle_count();

        /* Drain lock-free event queue from Core 0 */
        size_t n_evt = 0;
        while (n_evt < 64 && p4_event_queue_pop(&s_evt_queue, &s_block_events[n_evt])) {
            n_evt++;
        }

        /* Clear stereo work buffers */
        memset(s_left, 0, frames * sizeof(float));
        memset(s_right, 0, frames * sizeof(float));

        /* Optional full-duplex ES8311 Line-In / Mic capture (I2S DIN = GPIO11) */
        if (s_rx_chan) {
            size_t rx_read = 0;
            if (i2s_channel_read(s_rx_chan, s_i2s_rx, tx_bytes, &rx_read, 0) == ESP_OK && rx_read == tx_bytes) {
                const float inv_i32 = 1.0f / 2147483648.0f;
                for (size_t i = 0; i < frames; i++) {
                    s_in_left[i]  = (float)s_i2s_rx[i * 2U] * inv_i32;
                    s_in_right[i] = (float)s_i2s_rx[i * 2U + 1] * inv_i32;
                }
            } else {
                memset(s_in_left, 0, frames * sizeof(float));
                memset(s_in_right, 0, frames * sizeof(float));
            }
        }

        /* Execute synth DSP render callback */
        if (s_cfg.render_cb) {
            s_cfg.render_cb(s_left, s_right, frames, s_block_events, n_evt, s_cfg.user_ctx);
        }

        /* Smoothed master gain + DC blocker + IRAM soft-knee limiter + peak metering */
        float pk_l = 0.0f;
        float pk_r = 0.0f;
        const float tgt_gain = s_master_gain;
        const bool gain_moving = (fabsf(tgt_gain - sm_gain) > 1e-5f);
        for (size_t i = 0; i < frames; i++) {
            if (gain_moving) sm_gain += 0.002f * (tgt_gain - sm_gain); /* ~10 ms zipper-free gain ramp */
            float xl = p4_fast_scrub(s_left[i]);
            float xr = p4_fast_scrub(s_right[i]);

            /* 1st-order DC blocker removes asymmetric saturation / voice-steal DC steps */
            float yl = xl - dc_x_l + dc_r * dc_y_l;
            float yr = xr - dc_x_r + dc_r * dc_y_r;
            dc_x_l = xl; dc_y_l = p4_fast_scrub(yl);
            dc_x_r = xr; dc_y_r = p4_fast_scrub(yr);

            /* Continuous smooth soft-limiter (no step transition at gain=1.01, zero hard clip) */
            float l = fast_tanhf(yl * sm_gain);
            float r = fast_tanhf(yr * sm_gain);

            float al = fabsf(l);
            float ar = fabsf(r);
            if (al > pk_l) pk_l = al;
            if (ar > pk_r) pk_r = ar;
            s_i2s_tx[i * 2U]     = (int32_t)(l * scale_i32);
            s_i2s_tx[i * 2U + 1] = (int32_t)(r * scale_i32);
        }

        uint32_t c_end = esp_cpu_get_cycle_count();
        float load_pct = ((float)(c_end - c_start) / block_budget_cycles) * 100.0f;
        s_stats.cpu_load_pct = load_pct;
        if (load_pct > s_stats.cpu_peak_pct) {
            s_stats.cpu_peak_pct = load_pct;
        }
        s_stats.peak_l = pk_l;
        s_stats.peak_r = pk_r;
        s_stats.blocks_rendered++;

        size_t written = 0;
        esp_err_t werr = i2s_channel_write(s_tx_chan, s_i2s_tx, tx_bytes, &written, pdMS_TO_TICKS(50));
        if (werr != ESP_OK || written != tx_bytes || load_pct >= 98.0f) {
            s_stats.xruns++;
        }
    }

    s_audio_task = NULL;
    vTaskDelete(NULL);
}

esp_err_t p4_audio_init(const p4_audio_config_t *config)
{
    if (!config || config->block_frames == 0 || config->block_frames > P4_AUDIO_MAX_BLOCK_FRAMES) {
        return ESP_ERR_INVALID_ARG;
    }

    s_cfg = *config;
    memset(&s_stats, 0, sizeof(s_stats));
    s_stats.sample_rate = s_cfg.sample_rate;
    s_stats.block_frames = s_cfg.block_frames;
    p4_event_queue_init(&s_evt_queue);

    /* Configure I2S Standard TX channel on Waveshare ESP32-P4-WIFI6-DEV-KIT pins.
     * 8x DMA descriptors (10.67 ms cushion @ 64 frames / 48 kHz) with high ISR priority
     * absorbs PSRAM / SDIO / Flash bursts on Core 0 without audible underrun crackles! */
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = 8;
    chan_cfg.dma_frame_num = s_cfg.block_frames;
    chan_cfg.auto_clear = true;
    chan_cfg.intr_priority = 3;
    ESP_ERROR_CHECK(i2s_new_channel(&chan_cfg, &s_tx_chan, s_cfg.enable_audio_in ? &s_rx_chan : NULL));

    i2s_std_config_t std_cfg = {
        .clk_cfg = {
            .sample_rate_hz = s_cfg.sample_rate,
            .clk_src = I2S_CLK_SRC_DEFAULT,
            .mclk_multiple = I2S_MCLK_MULTIPLE_256,
        },
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_32BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = P4SYNTH_BOARD_I2S_MCLK_GPIO,
            .bclk = P4SYNTH_BOARD_I2S_SCLK_GPIO,
            .ws   = P4SYNTH_BOARD_I2S_LRCK_GPIO,
            .dout = P4SYNTH_BOARD_I2S_DOUT_GPIO,
            .din  = s_cfg.enable_audio_in ? P4SYNTH_BOARD_I2S_DIN_GPIO : I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_tx_chan, &std_cfg));
    /* Pre-load DMA descriptors with silence before enabling clocks & ES8311 PA (zero boot pop!) */
    memset(s_i2s_tx, 0, sizeof(s_i2s_tx));
    size_t preload_written = 0;
    for (int p = 0; p < 4; p++) {
        i2s_channel_preload_data(s_tx_chan, s_i2s_tx, s_cfg.block_frames * 2U * sizeof(int32_t), &preload_written);
    }
    ESP_ERROR_CHECK(i2s_channel_enable(s_tx_chan));
    if (s_rx_chan) {
        ESP_ERROR_CHECK(i2s_channel_init_std_mode(s_rx_chan, &std_cfg));
        ESP_ERROR_CHECK(i2s_channel_enable(s_rx_chan));
    }

    /* Initialize ES8311 codec over I2C (after MCLK is running) */
    p4_es8311_config_t codec_cfg = {
        .i2c_sda_gpio = P4SYNTH_BOARD_I2C_SDA_GPIO,
        .i2c_scl_gpio = P4SYNTH_BOARD_I2C_SCL_GPIO,
        .pa_ctrl_gpio = P4SYNTH_BOARD_PA_CTRL_GPIO,
        .i2c_addr = P4SYNTH_BOARD_ES8311_ADDR,
        .sample_rate = s_cfg.sample_rate,
        .volume_pct = s_cfg.volume_pct,
        .enable_speaker_pa = s_cfg.enable_speaker_pa,
        .enable_adc = s_cfg.enable_audio_in,
        .mic_gain_db = s_cfg.mic_gain_db,
    };
    ESP_ERROR_CHECK(p4_es8311_init(&codec_cfg));

    float block_ms = (1000.0f * (float)s_cfg.block_frames) / (float)s_cfg.sample_rate;
    ESP_LOGI(TAG, "Core 1 audio engine initialized: %lu Hz, %u frames (%.2f ms/block)",
             (unsigned long)s_cfg.sample_rate, (unsigned)s_cfg.block_frames, block_ms);
    return ESP_OK;
}

esp_err_t p4_audio_start(void)
{
    if (s_running) {
        return ESP_OK;
    }
    s_running = true;
    BaseType_t ok = xTaskCreatePinnedToCore(
        audio_core1_task,
        "p4_audio_rt",
        8192,
        NULL,
        configMAX_PRIORITIES - 1,
        &s_audio_task,
        1 /* Pin strictly to Core 1 */
    );
    if (ok != pdPASS) {
        s_running = false;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t p4_audio_stop(void)
{
    s_running = false;
    return ESP_OK;
}

esp_err_t p4_audio_set_volume(uint8_t volume_pct)
{
    return p4_es8311_set_volume(volume_pct);
}

esp_err_t p4_audio_set_speaker_pa(bool enable)
{
    return p4_es8311_set_speaker_pa(enable);
}

void p4_audio_set_gain(float gain)
{
    if (!isfinite(gain)) return;
    if (gain < 0.25f) gain = 0.25f;
    if (gain > 6.0f)  gain = 6.0f;
    s_master_gain = gain;
}

float p4_audio_get_gain(void)
{
    return s_master_gain;
}

bool p4_audio_post_event(const p4_event_t *evt)
{
    if (!evt) return false;
    p4_event_t copy = *evt;
    if (copy.sample_offset == 0 && s_running && s_cfg.sample_rate > 0 && s_cfg.block_frames > 1) {
        int64_t t0 = atomic_load_explicit(&s_block_start_us, memory_order_relaxed);
        if (t0 > 0) {
            int64_t dt_us = esp_timer_get_time() - t0;
            if (dt_us > 0 && dt_us < 20000) {
                uint32_t off = (uint32_t)(((uint64_t)dt_us * (uint64_t)s_cfg.sample_rate) / 1000000ULL);
                if (off >= s_cfg.block_frames) off = s_cfg.block_frames - 1U;
                copy.sample_offset = (uint16_t)off;
            }
        }
    }
    return p4_event_queue_push(&s_evt_queue, &copy);
}

void IRAM_ATTR p4_audio_render_sliced(
    float *left,
    float *right,
    size_t num_frames,
    const p4_event_t *events,
    size_t num_events,
    p4_audio_event_fn_t on_event,
    p4_audio_span_fn_t render_span,
    void *ctx)
{
    if (!render_span || num_frames == 0) return;
    if (!events || num_events == 0) {
        render_span(left, right, num_frames, ctx);
        return;
    }

    size_t cur = 0;
    for (size_t e = 0; e < num_events; e++) {
        size_t target = events[e].sample_offset;
        if (target > num_frames) target = num_frames;
        if (target > cur) {
            render_span(left + cur, right + cur, target - cur, ctx);
            cur = target;
        }
        if (on_event) {
            on_event(&events[e], ctx);
        }
    }
    if (cur < num_frames) {
        render_span(left + cur, right + cur, num_frames - cur, ctx);
    }
}

void p4_audio_get_stats(p4_audio_stats_t *out)
{
    if (out) {
        *out = s_stats;
    }
}

esp_err_t p4_audio_set_input_gain(uint8_t mic_gain_db, uint8_t adc_vol_pct)
{
    return p4_es8311_set_adc_gain(mic_gain_db, adc_vol_pct);
}

size_t IRAM_ATTR p4_audio_read_in(float *left, float *right, size_t num_frames)
{
    if (!left || !right || num_frames == 0) return 0;
    size_t n = (num_frames > s_cfg.block_frames) ? s_cfg.block_frames : num_frames;
    if (!s_rx_chan) {
        memset(left, 0, num_frames * sizeof(float));
        memset(right, 0, num_frames * sizeof(float));
        return 0;
    }
    memcpy(left, s_in_left, n * sizeof(float));
    memcpy(right, s_in_right, n * sizeof(float));
    if (n < num_frames) {
        memset(left + n, 0, (num_frames - n) * sizeof(float));
        memset(right + n, 0, (num_frames - n) * sizeof(float));
    }
    return n;
}

const float *p4_audio_in_left(void)  { return s_in_left; }
const float *p4_audio_in_right(void) { return s_in_right; }
