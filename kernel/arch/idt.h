#ifndef BOXOS_ARCH_IDT_H
#define BOXOS_ARCH_IDT_H

#include <stdint.h>

void idt_init(void);
void idt_set_gate(int vector, uint32_t handler, uint8_t dpl);

#endif
