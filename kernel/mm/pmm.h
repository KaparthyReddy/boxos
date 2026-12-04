#ifndef BOXOS_MM_PMM_H
#define BOXOS_MM_PMM_H

#include <stdbool.h>
#include <stdint.h>

#define PAGE_SIZE 4096u

void pmm_init(void);
uint32_t pmm_alloc_frame(void);
uint32_t pmm_alloc_contiguous(uint32_t count);
void pmm_free_frame(uint32_t phys);
bool pmm_frame_used(uint32_t phys);
uint32_t pmm_free_frames(void);
uint32_t pmm_usable_frames(void);
uint32_t pmm_top(void);

#endif
