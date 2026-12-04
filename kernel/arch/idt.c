#include "arch/idt.h"

#include "arch/gdt.h"
#include "arch/isr.h"
#include "lib/string.h"

typedef struct __attribute__((packed)) {
    uint16_t offset_lo;
    uint16_t selector;
    uint8_t zero;
    uint8_t type_attr;
    uint16_t offset_hi;
} IdtEntry;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} IdtPtr;

static IdtEntry idt[256];

void idt_set_gate(int vector, uint32_t handler, uint8_t dpl) {
    idt[vector].offset_lo = (uint16_t)(handler & 0xFFFFu);
    idt[vector].selector = SEL_KCODE;
    idt[vector].zero = 0;
    idt[vector].type_attr = (uint8_t)(0x8Eu | ((dpl & 3u) << 5));
    idt[vector].offset_hi = (uint16_t)((handler >> 16) & 0xFFFFu);
}

void idt_init(void) {
    memset(idt, 0, sizeof idt);
    for (int v = 0; v < 48; v++) {
        idt_set_gate(v, isr_stub_table[v], 0);
    }
    idt_set_gate(0x80, (uint32_t)(uintptr_t)isr_syscall, 3);
    IdtPtr ptr = {(uint16_t)(sizeof idt - 1), (uint32_t)(uintptr_t)idt};
    __asm__ volatile("lidt %0" : : "m"(ptr));
}
