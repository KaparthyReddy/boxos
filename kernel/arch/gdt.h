#ifndef BOXOS_ARCH_GDT_H
#define BOXOS_ARCH_GDT_H

#include <stdint.h>

#define SEL_KCODE 0x08
#define SEL_KDATA 0x10
#define SEL_UCODE 0x1B
#define SEL_UDATA 0x23
#define SEL_TSS 0x28

void gdt_init(void);
void tss_set_kernel_stack(uint32_t esp0);

#endif
