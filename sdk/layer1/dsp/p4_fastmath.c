#include "p4synth/p4_fastmath.h"
#include <stdbool.h>
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

DRAM_ATTR float g_p4_sin_lut[P4_FASTMATH_SIN_SIZE + 1U];
static bool s_fastmath_inited = false;

void p4_fastmath_init(void)
{
    if (s_fastmath_inited) return;
    for (uint32_t i = 0; i <= P4_FASTMATH_SIN_SIZE; i++) {
        double angle = (2.0 * M_PI * (double)i) / (double)P4_FASTMATH_SIN_SIZE;
        g_p4_sin_lut[i] = (float)sin(angle);
    }
    g_p4_sin_lut[P4_FASTMATH_SIN_SIZE] = 0.0f;
    s_fastmath_inited = true;
}
