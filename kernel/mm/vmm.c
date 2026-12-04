#include "mm/vmm.h"

#include "lib/string.h"
#include "panic.h"

#define PDE_COUNT 1024u
#define MAX_KERNEL_PDES 256u
#define ADDR_MASK 0xFFFFF000u
#define USER_PDE_FIRST (USER_BASE >> 22)
#define USER_PDE_END (USER_TOP >> 22)
#define MAP_FLAGS (PTE_WRITE | PTE_USER | PTE_OWNED)

static uint32_t kernel_pd;
static uint32_t current_pd;
static uint32_t kernel_pdes;

static inline uint32_t *as_table(uint32_t phys) {
    return (uint32_t *)(uintptr_t)phys;
}

static uint32_t alloc_table(void) {
    uint32_t f = pmm_alloc_frame();
    if (f != 0) {
        memset(as_table(f), 0, PAGE_SIZE);
    }
    return f;
}

void vmm_switch(uint32_t pd) {
    current_pd = pd;
    __asm__ volatile("mov %0, %%cr3" : : "r"(pd) : "memory");
}

void vmm_init(void) {
    kernel_pdes = (pmm_top() + 0x3FFFFFu) >> 22;
    if (kernel_pdes > MAX_KERNEL_PDES) {
        kernel_pdes = MAX_KERNEL_PDES;
    }
    kernel_pd = alloc_table();
    if (kernel_pd == 0) {
        kpanic("vmm: out of memory for the kernel page directory");
    }
    uint32_t *pd = as_table(kernel_pd);
    for (uint32_t i = 0; i < kernel_pdes; i++) {
        uint32_t pt_phys = alloc_table();
        if (pt_phys == 0) {
            kpanic("vmm: out of memory for kernel page tables");
        }
        uint32_t *pt = as_table(pt_phys);
        for (uint32_t j = 0; j < 1024; j++) {
            uint32_t phys = (i * 1024u + j) << 12;
            pt[j] = phys == 0 ? 0 : (phys | PTE_PRESENT | PTE_WRITE);
        }
        pd[i] = pt_phys | PTE_PRESENT | PTE_WRITE;
    }
    vmm_switch(kernel_pd);
    uint32_t cr0;
    __asm__ volatile("mov %%cr0, %0" : "=r"(cr0));
    cr0 |= 0x80010000u;
    __asm__ volatile("mov %0, %%cr0" : : "r"(cr0) : "memory");
}

uint32_t vmm_kernel_pd(void) {
    return kernel_pd;
}

uint32_t vmm_current(void) {
    return current_pd;
}

uint32_t vmm_create_space(void) {
    uint32_t pd_phys = alloc_table();
    if (pd_phys == 0) {
        return 0;
    }
    uint32_t *pd = as_table(pd_phys);
    const uint32_t *kpd = as_table(kernel_pd);
    for (uint32_t i = 0; i < kernel_pdes; i++) {
        pd[i] = kpd[i];
    }
    return pd_phys;
}

void vmm_destroy_space(uint32_t pd_phys) {
    if (pd_phys == current_pd || pd_phys == kernel_pd) {
        kpanic("vmm: cannot destroy the active or kernel address space");
    }
    uint32_t *pd = as_table(pd_phys);
    for (uint32_t i = USER_PDE_FIRST; i < USER_PDE_END; i++) {
        if ((pd[i] & PTE_PRESENT) == 0) {
            continue;
        }
        uint32_t pt_phys = pd[i] & ADDR_MASK;
        uint32_t *pt = as_table(pt_phys);
        for (uint32_t j = 0; j < 1024; j++) {
            if ((pt[j] & PTE_PRESENT) != 0 && (pt[j] & PTE_OWNED) != 0) {
                pmm_free_frame(pt[j] & ADDR_MASK);
            }
        }
        pmm_free_frame(pt_phys);
    }
    pmm_free_frame(pd_phys);
}

static uint32_t *get_pte(uint32_t pd_phys, uint32_t virt, bool create) {
    uint32_t *pd = as_table(pd_phys);
    uint32_t pdi = virt >> 22;
    if ((pd[pdi] & PTE_PRESENT) == 0) {
        if (!create) {
            return NULL;
        }
        uint32_t pt = alloc_table();
        if (pt == 0) {
            return NULL;
        }
        pd[pdi] = pt | PTE_PRESENT | PTE_WRITE | PTE_USER;
    }
    uint32_t *pt = as_table(pd[pdi] & ADDR_MASK);
    return &pt[(virt >> 12) & 0x3FFu];
}

static bool user_page(uint32_t virt) {
    return virt >= USER_BASE && virt < USER_TOP && (virt & (PAGE_SIZE - 1u)) == 0;
}

bool vmm_map(uint32_t pd, uint32_t virt, uint32_t phys, uint32_t flags) {
    if (!user_page(virt) || (phys & (PAGE_SIZE - 1u)) != 0) {
        return false;
    }
    uint32_t *pte = get_pte(pd, virt, true);
    if (pte == NULL || (*pte & PTE_PRESENT) != 0) {
        return false;
    }
    *pte = phys | (flags & MAP_FLAGS) | PTE_PRESENT;
    if (pd == current_pd) {
        __asm__ volatile("invlpg (%0)" : : "r"(virt) : "memory");
    }
    return true;
}

bool vmm_map_alloc(uint32_t pd, uint32_t virt, uint32_t flags) {
    if (!user_page(virt)) {
        return false;
    }
    uint32_t *existing = get_pte(pd, virt, false);
    if (existing != NULL && (*existing & PTE_PRESENT) != 0) {
        return false;
    }
    uint32_t frame = pmm_alloc_frame();
    if (frame == 0) {
        return false;
    }
    memset(as_table(frame), 0, PAGE_SIZE);
    if (!vmm_map(pd, virt, frame, flags | PTE_OWNED)) {
        pmm_free_frame(frame);
        return false;
    }
    return true;
}

bool vmm_unmap(uint32_t pd, uint32_t virt) {
    if (!user_page(virt)) {
        return false;
    }
    uint32_t *pte = get_pte(pd, virt, false);
    if (pte == NULL || (*pte & PTE_PRESENT) == 0) {
        return false;
    }
    if ((*pte & PTE_OWNED) != 0) {
        pmm_free_frame(*pte & ADDR_MASK);
    }
    *pte = 0;
    if (pd == current_pd) {
        __asm__ volatile("invlpg (%0)" : : "r"(virt) : "memory");
    }
    return true;
}

bool vmm_translate(uint32_t pd, uint32_t virt, uint32_t *phys, uint32_t *flags) {
    uint32_t *pte = get_pte(pd, virt, false);
    if (pte == NULL || (*pte & PTE_PRESENT) == 0) {
        return false;
    }
    if (phys != NULL) {
        *phys = (*pte & ADDR_MASK) | (virt & (PAGE_SIZE - 1u));
    }
    if (flags != NULL) {
        *flags = *pte & (PTE_WRITE | PTE_USER | PTE_OWNED);
    }
    return true;
}

bool vmm_user_range_ok(uint32_t pd, uint32_t virt, size_t len, bool write) {
    if (len == 0) {
        return true;
    }
    uint32_t end = virt + (uint32_t)len;
    if (end < virt || virt < USER_BASE || end > USER_TOP) {
        return false;
    }
    for (uint32_t page = virt & ADDR_MASK; page < end; page += PAGE_SIZE) {
        uint32_t flags = 0;
        if (!vmm_translate(pd, page, NULL, &flags) || (flags & PTE_USER) == 0) {
            return false;
        }
        if (write && (flags & PTE_WRITE) == 0) {
            return false;
        }
    }
    return true;
}

bool vmm_copy_to(uint32_t pd, uint32_t virt, const void *src, size_t n) {
    if (!vmm_user_range_ok(pd, virt, n, true)) {
        return false;
    }
    const uint8_t *s = src;
    while (n > 0) {
        uint32_t phys = 0;
        vmm_translate(pd, virt, &phys, NULL);
        size_t chunk = PAGE_SIZE - (virt & (PAGE_SIZE - 1u));
        if (chunk > n) {
            chunk = n;
        }
        memcpy((void *)(uintptr_t)phys, s, chunk);
        s += chunk;
        virt += (uint32_t)chunk;
        n -= chunk;
    }
    return true;
}

bool vmm_copy_from(uint32_t pd, void *dst, uint32_t virt, size_t n) {
    if (!vmm_user_range_ok(pd, virt, n, false)) {
        return false;
    }
    uint8_t *d = dst;
    while (n > 0) {
        uint32_t phys = 0;
        vmm_translate(pd, virt, &phys, NULL);
        size_t chunk = PAGE_SIZE - (virt & (PAGE_SIZE - 1u));
        if (chunk > n) {
            chunk = n;
        }
        memcpy(d, (const void *)(uintptr_t)phys, chunk);
        d += chunk;
        virt += (uint32_t)chunk;
        n -= chunk;
    }
    return true;
}
