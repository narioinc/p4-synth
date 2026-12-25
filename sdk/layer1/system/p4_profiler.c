#include "p4synth/p4_profiler.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include <stdio.h>
#include <string.h>

void p4_profiler_init(p4_profiler_t *p, uint32_t sample_rate, uint16_t block_frames)
{
    if (!p) return;
    memset(p, 0, sizeof(*p));
    if (sample_rate == 0) sample_rate = 48000U;
    if (block_frames == 0) block_frames = 64U;
    p->budget_us = ((float)block_frames * 1000000.0f) / (float)sample_rate;
}

int p4_profiler_register_slot(p4_profiler_t *p, const char *name)
{
    if (!p || !name || p->num_slots >= P4_PROF_MAX_SLOTS) return -1;
    int id = (int)p->num_slots++;
    memset(&p->slots[id], 0, sizeof(p->slots[id]));
    p->slots[id].name = name;
    return id;
}

void IRAM_ATTR p4_profiler_begin(p4_profiler_t *p, int slot_id)
{
    if (!p || slot_id < 0 || slot_id >= (int)p->num_slots) return;
    p->slots[slot_id].start_us = (uint64_t)esp_timer_get_time();
}

void IRAM_ATTR p4_profiler_end(p4_profiler_t *p, int slot_id)
{
    if (!p || slot_id < 0 || slot_id >= (int)p->num_slots) return;
    uint64_t now = (uint64_t)esp_timer_get_time();
    p4_prof_slot_t *s = &p->slots[slot_id];
    uint32_t dt = (now >= s->start_us) ? (uint32_t)(now - s->start_us) : 0U;
    s->last_us = dt;
    s->avg_us  = (s->avg_us == 0.0f) ? (float)dt : (0.95f * s->avg_us + 0.05f * (float)dt);
    if (dt > s->peak_us) s->peak_us = dt;
}

void IRAM_ATTR p4_profiler_commit_block(p4_profiler_t *p, uint32_t total_block_us)
{
    if (!p || p->budget_us <= 1.0f) return;
    float pct = ((float)total_block_us * 100.0f) / p->budget_us;
    p->total_cpu_pct = 0.92f * p->total_cpu_pct + 0.08f * pct;
    if ((float)total_block_us > p->budget_us) {
        p->xruns++;
    }
}

void p4_profiler_sample_memory(p4_profiler_t *p)
{
    if (!p) return;
    p->free_sram_kb  = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024U);
    p->min_sram_kb   = (uint32_t)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024U);
    p->free_psram_kb = (uint32_t)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024U);
}

void p4_profiler_reset_peaks(p4_profiler_t *p)
{
    if (!p) return;
    p->xruns = 0;
    for (uint8_t i = 0; i < p->num_slots; i++) {
        p->slots[i].peak_us = 0;
    }
}

void p4_profiler_format_hud(const p4_profiler_t *p, char *out_buf, size_t max_len)
{
    if (!p || !out_buf || max_len == 0) return;
    snprintf(out_buf, max_len, "CPU %4.1f%% | XR %lu | SRAM %luK | PSRAM %.1fM",
             p->total_cpu_pct,
             (unsigned long)p->xruns,
             (unsigned long)p->free_sram_kb,
             (float)p->free_psram_kb / 1024.0f);
}
