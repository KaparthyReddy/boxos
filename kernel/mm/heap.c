#include "mm/heap.h"

#include "lib/string.h"
#include "mm/pmm.h"
#include "panic.h"

#define HEAP_USED_MAGIC 0xA110CA7Eu
#define HEAP_FREE_MAGIC 0xF4EEB10Cu
#define HEAP_MAX_FRAMES 8192u
#define HEAP_MIN_FRAMES 64u

typedef struct Block {
    uint32_t magic;
    uint32_t size;
    struct Block *prev;
    struct Block *next;
} Block;

#define HDR ((uint32_t)sizeof(Block))
#define MIN_SPLIT (HDR + 16u)

static Block *first_block;
static uintptr_t heap_base;
static uintptr_t heap_end;

static uint32_t round16(size_t n) {
    return (uint32_t)((n + 15u) & ~(size_t)15u);
}

void heap_init(void) {
    uint32_t frames = pmm_free_frames() / 4u;
    if (frames > HEAP_MAX_FRAMES) {
        frames = HEAP_MAX_FRAMES;
    }
    uint32_t base = 0;
    while (frames >= HEAP_MIN_FRAMES) {
        base = pmm_alloc_contiguous(frames);
        if (base != 0) {
            break;
        }
        frames /= 2u;
    }
    if (base == 0) {
        kpanic("heap: cannot reserve %u frames", HEAP_MIN_FRAMES);
    }
    heap_base = base;
    heap_end = base + (uintptr_t)frames * PAGE_SIZE;
    first_block = (Block *)heap_base;
    first_block->magic = HEAP_FREE_MAGIC;
    first_block->size = frames * PAGE_SIZE - HDR;
    first_block->prev = NULL;
    first_block->next = NULL;
}

static void split(Block *b, uint32_t need) {
    if (b->size >= need + MIN_SPLIT) {
        Block *rest = (Block *)((uint8_t *)(b + 1) + need);
        rest->magic = HEAP_FREE_MAGIC;
        rest->size = b->size - need - HDR;
        rest->prev = b;
        rest->next = b->next;
        if (b->next != NULL) {
            b->next->prev = rest;
        }
        b->next = rest;
        b->size = need;
    }
}

static void merge_next(Block *b) {
    Block *n = b->next;
    if (n != NULL && b->magic == HEAP_FREE_MAGIC && n->magic == HEAP_FREE_MAGIC) {
        b->size += HDR + n->size;
        b->next = n->next;
        if (n->next != NULL) {
            n->next->prev = b;
        }
        n->magic = 0;
    }
}

static Block *block_of(void *p) {
    uintptr_t addr = (uintptr_t)p;
    if (addr < heap_base + HDR || addr >= heap_end || (addr & 15u) != 0) {
        kpanic("heap: pointer %p is not from the kernel heap", p);
    }
    Block *b = (Block *)p - 1;
    if (b->magic != HEAP_USED_MAGIC) {
        kpanic("heap: invalid pointer or double free (%p)", p);
    }
    return b;
}

void *kmalloc(size_t n) {
    if (n == 0) {
        n = 1;
    }
    if (n > heap_end - heap_base) {
        return NULL;
    }
    uint32_t need = round16(n);
    for (Block *b = first_block; b != NULL; b = b->next) {
        if (b->magic == HEAP_FREE_MAGIC && b->size >= need) {
            split(b, need);
            b->magic = HEAP_USED_MAGIC;
            return b + 1;
        }
    }
    return NULL;
}

void *kzalloc(size_t n) {
    void *p = kmalloc(n);
    if (p != NULL) {
        memset(p, 0, n);
    }
    return p;
}

void *kcalloc(size_t count, size_t size) {
    if (count != 0 && size > 0xFFFFFFFFu / count) {
        return NULL;
    }
    return kzalloc(count * size);
}

void kfree(void *p) {
    if (p == NULL) {
        return;
    }
    Block *b = block_of(p);
    b->magic = HEAP_FREE_MAGIC;
    merge_next(b);
    if (b->prev != NULL && b->prev->magic == HEAP_FREE_MAGIC) {
        merge_next(b->prev);
    }
}

void *krealloc(void *p, size_t n) {
    if (p == NULL) {
        return kmalloc(n);
    }
    if (n == 0) {
        kfree(p);
        return NULL;
    }
    Block *b = block_of(p);
    if (n > heap_end - heap_base) {
        return NULL;
    }
    uint32_t need = round16(n);
    if (need <= b->size) {
        split(b, need);
        if (b->next != NULL) {
            merge_next(b->next);
        }
        return p;
    }
    Block *next = b->next;
    if (next != NULL && next->magic == HEAP_FREE_MAGIC && b->size + HDR + next->size >= need) {
        b->size += HDR + next->size;
        b->next = next->next;
        if (next->next != NULL) {
            next->next->prev = b;
        }
        next->magic = 0;
        split(b, need);
        return p;
    }
    void *q = kmalloc(n);
    if (q == NULL) {
        return NULL;
    }
    memcpy(q, p, b->size);
    kfree(p);
    return q;
}

void heap_stats(HeapStats *out) {
    memset(out, 0, sizeof *out);
    out->total = (uint32_t)(heap_end - heap_base);
    for (Block *b = first_block; b != NULL; b = b->next) {
        out->blocks++;
        if (b->magic == HEAP_USED_MAGIC) {
            out->used += b->size;
            out->used_blocks++;
        } else {
            out->free_bytes += b->size;
            if (b->size > out->largest_free) {
                out->largest_free = b->size;
            }
        }
    }
}

bool heap_check(void) {
    if (first_block == NULL || (uintptr_t)first_block != heap_base || first_block->prev != NULL) {
        return false;
    }
    uintptr_t cursor = heap_base;
    Block *prev = NULL;
    for (Block *b = first_block; b != NULL; b = b->next) {
        if ((uintptr_t)b != cursor || b->prev != prev) {
            return false;
        }
        if (b->magic != HEAP_USED_MAGIC && b->magic != HEAP_FREE_MAGIC) {
            return false;
        }
        if ((b->size & 15u) != 0 || cursor + HDR + b->size > heap_end) {
            return false;
        }
        if (prev != NULL && prev->magic == HEAP_FREE_MAGIC && b->magic == HEAP_FREE_MAGIC) {
            return false;
        }
        cursor += HDR + b->size;
        prev = b;
    }
    return cursor == heap_end;
}
