#pragma once
#include <stdlib.h>
#include <stddef.h>
#define MALLOC_CAP_SPIRAM   (1U << 0)
#define MALLOC_CAP_INTERNAL (1U << 1)
#define MALLOC_CAP_8BIT     (1U << 2)
#define MALLOC_CAP_DMA      (1U << 3)
#define MALLOC_CAP_DEFAULT  (1U << 4)
static inline void *heap_caps_malloc(size_t size, unsigned int caps) { (void)caps; return malloc(size); }
static inline void *heap_caps_calloc(size_t n, size_t size, unsigned int caps) { (void)caps; return calloc(n, size); }
static inline void *heap_caps_aligned_calloc(size_t alignment, size_t n, size_t size, unsigned int caps) { (void)alignment; (void)caps; return calloc(n, size); }
static inline void  heap_caps_free(void *ptr) { free(ptr); }
