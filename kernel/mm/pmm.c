#include "mm/pmm.h"

#include "bootinfo.h"
#include "lib/string.h"
#include "panic.h"

#define MAX_FRAMES (1u << 18)
#define LOW_LIMIT 0x100000ull
#define HIGH_LIMIT 0x40000000ull

static uint32_t bitmap[MAX_FRAMES / 32];
static uint32_t top_frame;
static uint32_t free_frames;
static uint32_t usable_frames;
static uint32_t search_hint;

static inline bool frame_test(uint32_t f) {
    return ((bitmap[f >> 5] >> (f & 31u)) & 1u) != 0;
}

static inline void frame_set_used(uint32_t f) {
    bitmap[f >> 5] |= 1u << (f & 31u);
}

static inline void frame_set_free(uint32_t f) {
    bitmap[f >> 5] &= ~(1u << (f & 31u));
}

void pmm_init(void) {
    const BootInfo *bi = bootinfo();
    memset(bitmap, 0xFF, sizeof bitmap);
    top_frame = 0;
    free_frames = 0;
    usable_frames = 0;
    search_hint = 0;
    for (uint32_t i = 0; i < bi->e820_count && i < BOOTINFO_MAX_ENTRIES; i++) {
        const E820Entry *e = &bi->entries[i];
        if (e->type != E820_USABLE || e->base_hi != 0) {
            continue;
        }
        uint64_t base = e->base_lo;
        uint64_t end = base + (((uint64_t)e->len_hi << 32) | e->len_lo);
        if (base < LOW_LIMIT) {
            base = LOW_LIMIT;
        }
        if (end > HIGH_LIMIT) {
            end = HIGH_LIMIT;
        }
        if (end <= base) {
            continue;
        }
        uint32_t first = (uint32_t)((base + PAGE_SIZE - 1) >> 12);
        uint32_t last = (uint32_t)(end >> 12);
        for (uint32_t f = first; f < last; f++) {
            if (frame_test(f)) {
                frame_set_free(f);
                free_frames++;
                usable_frames++;
            }
        }
        if (last > top_frame) {
            top_frame = last;
        }
    }
    if (free_frames == 0) {
        kpanic("pmm: no usable memory above 1 MB");
    }
}

uint32_t pmm_alloc_frame(void) {
    if (free_frames == 0) {
        return 0;
    }
    uint32_t start = search_hint < top_frame ? search_hint : 0;
    for (uint32_t n = 0; n < top_frame; n++) {
        uint32_t f = start + n;
        if (f >= top_frame) {
            f -= top_frame;
        }
        if (!frame_test(f)) {
            frame_set_used(f);
            free_frames--;
            search_hint = f + 1;
            return f << 12;
        }
    }
    return 0;
}

uint32_t pmm_alloc_contiguous(uint32_t count) {
    if (count == 0 || count > free_frames) {
        return 0;
    }
    uint32_t run = 0;
    for (uint32_t f = 0; f < top_frame; f++) {
        if (frame_test(f)) {
            run = 0;
            continue;
        }
        run++;
        if (run == count) {
            uint32_t first = f + 1 - count;
            for (uint32_t i = first; i <= f; i++) {
                frame_set_used(i);
            }
            free_frames -= count;
            return first << 12;
        }
    }
    return 0;
}

void pmm_free_frame(uint32_t phys) {
    uint32_t f = phys >> 12;
    if ((phys & (PAGE_SIZE - 1u)) != 0 || f >= top_frame || (uint64_t)phys < LOW_LIMIT) {
        kpanic("pmm: bad free of %p", (void *)(uintptr_t)phys);
    }
    if (!frame_test(f)) {
        kpanic("pmm: double free of %p", (void *)(uintptr_t)phys);
    }
    frame_set_free(f);
    free_frames++;
    if (f < search_hint) {
        search_hint = f;
    }
}

bool pmm_frame_used(uint32_t phys) {
    uint32_t f = phys >> 12;
    if (f >= MAX_FRAMES) {
        return true;
    }
    return frame_test(f);
}

uint32_t pmm_free_frames(void) {
    return free_frames;
}

uint32_t pmm_usable_frames(void) {
    return usable_frames;
}

uint32_t pmm_top(void) {
    return top_frame << 12;
}
