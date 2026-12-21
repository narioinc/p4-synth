#pragma once
#include <stdint.h>
#include "felucca_bsp_p4.h"

extern void fm1_timer5_irq(void);

static inline void fm1_timer5_start(void (*isr)(void), uint32_t prio)
{
    (void)isr; (void)prio;
    felucca_p4_start_timer5(fm1_timer5_irq);
}
static inline void fm1_timer5_ack(void) { }
static inline void isr_timer5(void) { fm1_timer5_irq(); }
