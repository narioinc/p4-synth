#pragma once
#include <stdint.h>
#include "felucca_bsp_p4.h"

#define FM1_AUDIO_HALF 0x80u

extern void fm1_alnk0_irq(void);

static inline uint8_t  fm1_audio_pending(void) { return FM1_AUDIO_HALF; }
static inline void     fm1_audio_ack_aux(uint8_t p) { (void)p; }
static inline uint32_t fm1_audio_free_half(void) { return felucca_p4_audio_free_half(); }
static inline void     fm1_audio_ack_half(void) { felucca_p4_audio_ack_half(); }
static inline void     fm1_audio_stop(void) { felucca_p4_stop_audio_pump(); }
static inline void     isr_alnk0(void) { fm1_alnk0_irq(); }

static inline void fm1_audio_init(int32_t *buf, uint32_t half_words, void (*isr)(void), uint32_t prio)
{
    (void)isr; (void)prio;
    felucca_p4_start_audio_pump(buf, half_words, fm1_alnk0_irq);
}
