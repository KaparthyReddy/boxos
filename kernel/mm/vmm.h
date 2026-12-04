#ifndef BOXOS_MM_VMM_H
#define BOXOS_MM_VMM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mm/pmm.h"

#define PTE_PRESENT 0x001u
#define PTE_WRITE 0x002u
#define PTE_USER 0x004u
#define PTE_OWNED 0x200u

#define USER_BASE 0x40000000u
#define USER_TOP 0xC0000000u

void vmm_init(void);
uint32_t vmm_kernel_pd(void);
uint32_t vmm_current(void);
void vmm_switch(uint32_t pd);

uint32_t vmm_create_space(void);
void vmm_destroy_space(uint32_t pd);

bool vmm_map(uint32_t pd, uint32_t virt, uint32_t phys, uint32_t flags);
bool vmm_map_alloc(uint32_t pd, uint32_t virt, uint32_t flags);
bool vmm_unmap(uint32_t pd, uint32_t virt);
bool vmm_translate(uint32_t pd, uint32_t virt, uint32_t *phys, uint32_t *flags);

bool vmm_user_range_ok(uint32_t pd, uint32_t virt, size_t len, bool write);
bool vmm_copy_to(uint32_t pd, uint32_t virt, const void *src, size_t n);
bool vmm_copy_from(uint32_t pd, void *dst, uint32_t virt, size_t n);

#endif
