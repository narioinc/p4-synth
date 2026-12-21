#pragma once
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern void fm1_timer5_irq(void);

static void fm1__timer5_task(void *arg)
{
    (void)arg;
    while (1) {
        fm1_timer5_irq();
        vTaskDelay(1);
    }
}

static inline void fm1_timer5_start(void (*isr)(void), uint32_t prio)
{
    (void)isr; (void)prio;
    /* Outrank fm1_main (prio 5) so fm1_ms always advances even during busy-waits */
    xTaskCreatePinnedToCore(fm1__timer5_task, "fm1_t5", 4096, NULL, 7, NULL, 0);
}
static inline void fm1_timer5_ack(void) { }
static inline void isr_timer5(void) { fm1_timer5_irq(); }
