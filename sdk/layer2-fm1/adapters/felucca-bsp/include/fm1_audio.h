#pragma once
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "p4synth_fm1/fm1_virt.h"

#define FM1_AUDIO_HALF 0x80u

extern void fm1_alnk0_irq(void);

static int32_t *fm1__abuf = NULL;
static uint32_t fm1__ahalf = 0;
static volatile uint32_t fm1__afill = 0;

static inline uint8_t fm1_audio_pending(void) { return FM1_AUDIO_HALF; }
static inline void fm1_audio_ack_aux(uint8_t p) { (void)p; }
static inline uint32_t fm1_audio_free_half(void) { return fm1__afill; }
static inline void fm1_audio_ack_half(void)
{
    if (fm1__abuf && fm1__ahalf > 0) {
        fm1_virt_audio_submit_q23(fm1__abuf + fm1__afill * fm1__ahalf, fm1__ahalf / 2u);
        fm1__afill ^= 1u;
    }
}
static inline void fm1_audio_stop(void) { fm1__abuf = NULL; }
static inline void isr_alnk0(void) { fm1_alnk0_irq(); }

static void fm1__audio_pump_task(void *arg)
{
    (void)arg;
    while (1) {
        if (fm1__abuf && fm1__ahalf > 0 && fm1_virt_audio_free_frames() >= (fm1__ahalf / 2u)) {
            uint32_t before = fm1__afill;
            fm1_alnk0_irq();
            if (fm1__afill == before) {
                vTaskDelay(1);
            }
        } else {
            vTaskDelay(1);
        }
    }
}

static inline void fm1_audio_init(int32_t *buf, uint32_t half_words, void (*isr)(void), uint32_t prio)
{
    (void)isr; (void)prio;
    fm1__abuf = buf;
    fm1__ahalf = half_words;
    fm1__afill = 0;
    /* Run on Core 1 so Core 0 stays free for UI + SDIO Web UI streaming */
    xTaskCreatePinnedToCore(fm1__audio_pump_task, "fm1_alnk", 8192, NULL, 12, NULL, 1);
}
