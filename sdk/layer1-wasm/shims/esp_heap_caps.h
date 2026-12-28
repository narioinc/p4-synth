#pragma once

#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>

#define MALLOC_CAP_DEFAULT  (1U << 0)
#define MALLOC_CAP_8BIT     (1U << 2)
#define MALLOC_CAP_32BIT    (1U << 1)
#define MALLOC_CAP_DMA      (1U << 3)
#define MALLOC_CAP_SPIRAM   (1U << 10)
#define MALLOC_CAP_INTERNAL (1U << 11)

static inline void *heap_caps_malloc(size_t size, uint32_t caps)
{
    (void)caps;
    return malloc(size);
}

static inline void *heap_caps_calloc(size_t n, size_t size, uint32_t caps)
{
    (void)caps;
    return calloc(n, size);
}

static inline void *heap_caps_realloc(void *ptr, size_t size, uint32_t caps)
{
    (void)caps;
    return realloc(ptr, size);
}

static inline void *heap_caps_aligned_alloc(size_t alignment, size_t size, uint32_t caps)
{
    (void)caps;
    void *p = NULL;
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    if (posix_memalign(&p, alignment, size) != 0) return NULL;
    return p;
}

static inline void *heap_caps_aligned_calloc(size_t alignment, size_t n, size_t size, uint32_t caps)
{
    size_t total = n * size;
    void *p = heap_caps_aligned_alloc(alignment, total, caps);
    if (p) {
        uint8_t *b = (uint8_t *)p;
        for (size_t i = 0; i < total; i++) b[i] = 0;
    }
    return p;
}

static inline void heap_caps_free(void *ptr) { free(ptr); }
static inline size_t heap_caps_get_free_size(uint32_t caps) { (void)caps; return 32U * 1024U * 1024U; }
static inline size_t heap_caps_get_minimum_free_size(uint32_t caps) { (void)caps; return 16U * 1024U * 1024U; }
static inline size_t heap_caps_get_total_size(uint32_t caps) { (void)caps; return 64U * 1024U * 1024U; }
