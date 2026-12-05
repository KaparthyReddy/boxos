#ifndef BOXOS_ARCH_IRQ_H
#define BOXOS_ARCH_IRQ_H

#include <stdint.h>

static inline uint32_t irq_save(void) {
    uint32_t flags;
    __asm__ volatile("pushfl\n popl %0\n cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(uint32_t flags) {
    __asm__ volatile("pushl %0\n popfl" : : "r"(flags) : "memory", "cc");
}

#endif
