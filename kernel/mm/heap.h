#ifndef BOXOS_MM_HEAP_H
#define BOXOS_MM_HEAP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t total;
    uint32_t used;
    uint32_t free_bytes;
    uint32_t largest_free;
    uint32_t blocks;
    uint32_t used_blocks;
} HeapStats;

void heap_init(void);
void *kmalloc(size_t n);
void *kzalloc(size_t n);
void *kcalloc(size_t count, size_t size);
void *krealloc(void *p, size_t n);
void kfree(void *p);
void heap_stats(HeapStats *out);
bool heap_check(void);

#endif
