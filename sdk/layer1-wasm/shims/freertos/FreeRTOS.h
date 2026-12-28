#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

typedef uint32_t TickType_t;
typedef int      BaseType_t;
typedef uint32_t UBaseType_t;
typedef void    *TaskHandle_t;

#define pdTRUE              1
#define pdFALSE             0
#define pdPASS              1
#define pdFAIL              0
#define portMAX_DELAY       0xFFFFFFFFUL
#define portTICK_PERIOD_MS  1U
#define pdMS_TO_TICKS(ms)   ((TickType_t)(ms))

#ifndef configTICK_RATE_HZ
#define configTICK_RATE_HZ  1000U
#endif
