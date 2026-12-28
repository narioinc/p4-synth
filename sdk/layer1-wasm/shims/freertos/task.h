#pragma once

#include "freertos/FreeRTOS.h"
#include "esp_timer.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
static inline void vTaskDelay(TickType_t ticks)
{
    emscripten_sleep((unsigned int)ticks);
}
#else
#include <unistd.h>
static inline void vTaskDelay(TickType_t ticks)
{
    usleep((useconds_t)ticks * 1000U);
}
#endif

static inline TickType_t xTaskGetTickCount(void)
{
    return (TickType_t)(esp_timer_get_time() / 1000LL);
}

static inline BaseType_t xTaskCreatePinnedToCore(
    void (*fn)(void *), const char *name, uint32_t stack, void *arg,
    UBaseType_t prio, TaskHandle_t *out, BaseType_t core)
{
    (void)fn; (void)name; (void)stack; (void)arg; (void)prio; (void)core;
    if (out) *out = NULL;
    return pdPASS;
}
