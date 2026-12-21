#include "p4synth/p4synth.h"
#include "esp_log.h"
#include "esp_dsp.h"

static const char *TAG = "p4synth_l1";

const char *p4synth_version_string(void)
{
    return "0.1.0";
}

esp_err_t p4synth_init(const p4synth_config_t *config)
{
    p4synth_config_t cfg = P4SYNTH_CONFIG_DEFAULT();
    if (config != NULL) {
        cfg = *config;
    }

    ESP_LOGI(TAG, "P4-1 Synth Layer 1 SDK v%s initializing (sr=%lu Hz, block=%u frames, speaker_pa=%d)",
             p4synth_version_string(),
             (unsigned long)cfg.sample_rate,
             (unsigned)cfg.block_frames,
             (int)cfg.enable_speaker_pa);

    /* Quick sanity check that ESP-DSP PIE SIMD math links cleanly */
    float a[4] __attribute__((aligned(16))) = {1.0f, 2.0f, 3.0f, 4.0f};
    float b[4] __attribute__((aligned(16))) = {0.5f, 0.5f, 0.5f, 0.5f};
    float dot = 0.0f;
    dsps_dotprod_f32(a, b, &dot, 4);
    ESP_LOGI(TAG, "ESP-DSP self-test dotprod=%.2f (expected 5.00)", dot);

    return ESP_OK;
}
