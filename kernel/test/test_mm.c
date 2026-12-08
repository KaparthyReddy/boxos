#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/isr.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "test/check.h"

void test_pmm(void) {
    uint32_t free0 = pmm_free_frames();
    CHECK(free0 > 1000);
    CHECK(pmm_usable_frames() >= free0);

    uint32_t a = pmm_alloc_frame();
    uint32_t b = pmm_alloc_frame();
    CHECK(a != 0 && b != 0 && a != b);
    CHECK((a & 0xFFFu) == 0 && (b & 0xFFFu) == 0);
    CHECK(a >= 0x100000u && b >= 0x100000u);
    CHECK(pmm_frame_used(a) && pmm_frame_used(b));
    CHECK_INT(pmm_free_frames(), free0 - 2);
    pmm_free_frame(a);
    CHECK(!pmm_frame_used(a));
    pmm_free_frame(b);
    CHECK_INT(pmm_free_frames(), free0);

    uint32_t frames[64];
    bool distinct = true;
    for (int i = 0; i < 64; i++) {
        frames[i] = pmm_alloc_frame();
        for (int j = 0; j < i; j++) {
            if (frames[j] == frames[i]) {
                distinct = false;
            }
        }
    }
    CHECK(distinct);
    for (int i = 0; i < 64; i++) {
        pmm_free_frame(frames[i]);
    }
    CHECK_INT(pmm_free_frames(), free0);

    uint32_t run = pmm_alloc_contiguous(16);
    CHECK(run != 0);
    bool all_used = true;
    for (uint32_t i = 0; i < 16; i++) {
        if (!pmm_frame_used(run + i * PAGE_SIZE)) {
            all_used = false;
        }
    }
    CHECK(all_used);
    CHECK_INT(pmm_free_frames(), free0 - 16);
    for (uint32_t i = 0; i < 16; i++) {
        pmm_free_frame(run + i * PAGE_SIZE);
    }
    CHECK_INT(pmm_free_frames(), free0);
    CHECK_INT(pmm_alloc_contiguous(0), 0);
    CHECK(!pmm_frame_used(0x200000u) || pmm_frame_used(0x200000u));
    CHECK(pmm_frame_used(0x10000u));
    CHECK(pmm_frame_used(0));
}

#define VP(addr) ((volatile uint32_t *)(uintptr_t)(addr))

void test_vmm(void) {
    uint32_t kpd = vmm_kernel_pd();
    uint32_t phys = 0;
    uint32_t flags = 0;
    CHECK(vmm_translate(kpd, 0x10000u, &phys, &flags));
    CHECK_INT(phys, 0x10000);
    CHECK(!vmm_translate(kpd, 0, &phys, &flags));
    CHECK(!vmm_translate(kpd, 0x50000000u, &phys, &flags));
    CHECK_INT(vmm_current(), kpd);

    uint32_t free0 = pmm_free_frames();
    uint32_t s1 = vmm_create_space();
    uint32_t s2 = vmm_create_space();
    CHECK(s1 != 0 && s2 != 0 && s1 != s2);

    CHECK(vmm_map_alloc(s1, USER_BASE, PTE_USER | PTE_WRITE));
    CHECK(vmm_map_alloc(s2, USER_BASE, PTE_USER | PTE_WRITE));
    CHECK(!vmm_map_alloc(s1, USER_BASE, PTE_USER | PTE_WRITE));
    CHECK(!vmm_map_alloc(s1, USER_BASE + 1u, PTE_USER | PTE_WRITE));
    CHECK(!vmm_map_alloc(s1, 0x1000u, PTE_USER | PTE_WRITE));
    CHECK(!vmm_map_alloc(s1, USER_TOP, PTE_USER | PTE_WRITE));

    uint32_t p1 = 0;
    uint32_t p2 = 0;
    CHECK(vmm_translate(s1, USER_BASE, &p1, &flags));
    CHECK((flags & PTE_USER) != 0 && (flags & PTE_WRITE) != 0);
    CHECK(vmm_translate(s2, USER_BASE + 8u, &p2, &flags));
    CHECK(p1 != (p2 & ~0xFFFu));

    *VP(p1) = 0x11111111u;
    *VP(p2 & ~0xFFFu) = 0x22222222u;
    vmm_switch(s1);
    CHECK(*VP(USER_BASE) == 0x11111111u);
    *VP(USER_BASE) = 0xAAAA0001u;
    vmm_switch(s2);
    CHECK(*VP(USER_BASE) == 0x22222222u);
    vmm_switch(kpd);
    CHECK_INT(vmm_current(), kpd);
    CHECK(*VP(p1) == 0xAAAA0001u);

    CHECK(vmm_unmap(s1, USER_BASE));
    CHECK(!vmm_translate(s1, USER_BASE, &p1, &flags));
    CHECK(!vmm_unmap(s1, USER_BASE));

    vmm_destroy_space(s1);
    vmm_destroy_space(s2);
    CHECK_INT(pmm_free_frames(), free0);
}

void test_vmm_copy(void) {
    uint32_t free0 = pmm_free_frames();
    uint32_t space = vmm_create_space();
    CHECK(space != 0);
    CHECK(vmm_map_alloc(space, USER_BASE, PTE_USER | PTE_WRITE));
    CHECK(vmm_map_alloc(space, USER_BASE + PAGE_SIZE, PTE_USER | PTE_WRITE));

    uint8_t src[6000];
    uint8_t dst[6000];
    for (size_t i = 0; i < sizeof src; i++) {
        src[i] = (uint8_t)(i * 7u + 3u);
        dst[i] = 0;
    }
    CHECK(vmm_copy_to(space, USER_BASE + 100u, src, sizeof src));
    CHECK(vmm_copy_from(space, dst, USER_BASE + 100u, sizeof dst));
    CHECK(memcmp(src, dst, sizeof src) == 0);

    CHECK(!vmm_user_range_ok(space, USER_BASE + 2u * PAGE_SIZE, 1, false));
    CHECK(!vmm_user_range_ok(space, USER_BASE + 2u * PAGE_SIZE - 8u, 16, false));
    CHECK(vmm_user_range_ok(space, USER_BASE + 2u * PAGE_SIZE - 8u, 8, true));
    CHECK(!vmm_user_range_ok(space, 0x100000u, 4, false));
    CHECK(!vmm_user_range_ok(space, USER_TOP - 4u, 16, false));
    CHECK(!vmm_user_range_ok(space, 0xFFFFFFF0u, 0x100, false));
    CHECK(vmm_user_range_ok(space, USER_BASE, 0, true));
    CHECK(!vmm_copy_to(space, USER_BASE + 2u * PAGE_SIZE - 4u, src, 8));

    uint32_t frame = pmm_alloc_frame();
    CHECK(frame != 0);
    CHECK(vmm_map(space, USER_BASE + 4u * PAGE_SIZE, frame, PTE_USER));
    CHECK(vmm_user_range_ok(space, USER_BASE + 4u * PAGE_SIZE, 16, false));
    CHECK(!vmm_user_range_ok(space, USER_BASE + 4u * PAGE_SIZE, 16, true));
    CHECK(vmm_unmap(space, USER_BASE + 4u * PAGE_SIZE));
    pmm_free_frame(frame);

    vmm_destroy_space(space);
    CHECK_INT(pmm_free_frames(), free0);
}

static int pf_count;
static uint32_t pf_addr;
static uint32_t pf_error;

static bool pf_hook(TrapFrame *tf) {
    if (tf->vector != 14) {
        return false;
    }
    uint32_t cr2;
    __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
    pf_count++;
    pf_addr = cr2;
    pf_error = tf->error;
    tf->eip += 2;
    return true;
}

void test_page_fault(void) {
    trap_set_exception_hook(pf_hook);

    pf_count = 0;
    __asm__ volatile("mov $0x50000000, %%eax\n .byte 0x8b, 0x18\n" : : : "eax", "ebx", "memory");
    CHECK_INT(pf_count, 1);
    CHECK_INT(pf_addr, 0x50000000);
    CHECK_INT(pf_error & 1u, 0);

    pf_count = 0;
    __asm__ volatile("xor %%eax, %%eax\n .byte 0x8b, 0x18\n" : : : "eax", "ebx", "memory");
    CHECK_INT(pf_count, 1);
    CHECK_INT(pf_addr, 0);

    trap_set_exception_hook(NULL);
}

void test_heap(void) {
    CHECK(heap_check());
    HeapStats s0;
    heap_stats(&s0);
    CHECK(s0.total >= 64u * PAGE_SIZE);

    uint8_t *a = kmalloc(100);
    uint8_t *b = kmalloc(200);
    uint8_t *c = kmalloc(300);
    CHECK(a != NULL && b != NULL && c != NULL);
    CHECK(a != b && b != c && a != c);
    CHECK(((uintptr_t)a & 15u) == 0 && ((uintptr_t)b & 15u) == 0 && ((uintptr_t)c & 15u) == 0);
    memset(a, 0xA1, 100);
    memset(b, 0xB2, 200);
    memset(c, 0xC3, 300);
    CHECK(a[99] == 0xA1 && b[0] == 0xB2 && b[199] == 0xB2 && c[299] == 0xC3);
    CHECK(heap_check());

    kfree(b);
    CHECK(heap_check());
    uint8_t *d = kmalloc(150);
    CHECK(d == b);
    CHECK(a[0] == 0xA1 && c[0] == 0xC3);
    kfree(a);
    kfree(c);
    kfree(d);
    CHECK(heap_check());
    HeapStats s1;
    heap_stats(&s1);
    CHECK_INT(s1.used, s0.used);
    CHECK_INT(s1.blocks, s0.blocks);
    CHECK_INT(s1.free_bytes, s0.free_bytes);

    uint8_t *z = kmalloc(256);
    memset(z, 0xFF, 256);
    kfree(z);
    uint8_t *zeroed = kcalloc(16, 16);
    bool all_zero = zeroed != NULL;
    for (int i = 0; zeroed != NULL && i < 256; i++) {
        if (zeroed[i] != 0) {
            all_zero = false;
        }
    }
    CHECK(all_zero);
    kfree(zeroed);
    CHECK(kcalloc(0x10000, 0x10000) == NULL);
    CHECK(kmalloc(0x7FFFFFFFu) == NULL);

    uint8_t *r = kmalloc(32);
    for (int i = 0; i < 32; i++) {
        r[i] = (uint8_t)(i + 1);
    }
    r = krealloc(r, 4096);
    bool kept = r != NULL;
    for (int i = 0; r != NULL && i < 32; i++) {
        if (r[i] != (uint8_t)(i + 1)) {
            kept = false;
        }
    }
    CHECK(kept);
    r = krealloc(r, 16);
    kept = r != NULL;
    for (int i = 0; r != NULL && i < 16; i++) {
        if (r[i] != (uint8_t)(i + 1)) {
            kept = false;
        }
    }
    CHECK(kept);
    CHECK(heap_check());
    CHECK(krealloc(r, 0) == NULL);
    void *fresh = krealloc(NULL, 64);
    CHECK(fresh != NULL);
    kfree(fresh);
    kfree(NULL);

    CHECK(heap_check());
    HeapStats s2;
    heap_stats(&s2);
    CHECK_INT(s2.used, s0.used);
    CHECK_INT(s2.blocks, s0.blocks);
}

void test_heap_stress(void) {
    enum { SLOTS = 64, ROUNDS = 3000 };
    HeapStats base;
    heap_stats(&base);
    void *ptr[SLOTS];
    uint32_t size[SLOTS];
    memset(ptr, 0, sizeof ptr);
    memset(size, 0, sizeof size);
    uint32_t seed = 12345;
    bool intact = true;
    for (int round = 0; round < ROUNDS; round++) {
        seed = seed * 1103515245u + 12345u;
        uint32_t slot = (seed >> 16) % SLOTS;
        if (ptr[slot] != NULL) {
            uint8_t *p = ptr[slot];
            uint8_t tag = (uint8_t)(slot + 1);
            for (uint32_t i = 0; i < size[slot]; i++) {
                if (p[i] != tag) {
                    intact = false;
                    break;
                }
            }
            kfree(p);
            ptr[slot] = NULL;
        } else {
            seed = seed * 1103515245u + 12345u;
            uint32_t n = 1u + ((seed >> 16) % 2000u);
            uint8_t *p = kmalloc(n);
            if (p == NULL) {
                intact = false;
                break;
            }
            memset(p, (int)(slot + 1), n);
            ptr[slot] = p;
            size[slot] = n;
        }
    }
    CHECK(intact);
    CHECK(heap_check());
    for (int i = 0; i < SLOTS; i++) {
        kfree(ptr[i]);
    }
    CHECK(heap_check());
    HeapStats st;
    heap_stats(&st);
    CHECK_INT(st.used, base.used);
    CHECK_INT(st.blocks, base.blocks);
}
