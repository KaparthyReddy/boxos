#include "arch/gdt.h"

#include <stddef.h>

#include "lib/string.h"

typedef struct __attribute__((packed)) {
    uint16_t limit_lo;
    uint16_t base_lo;
    uint8_t base_mid;
    uint8_t access;
    uint8_t gran;
    uint8_t base_hi;
} GdtEntry;

typedef struct __attribute__((packed)) {
    uint16_t limit;
    uint32_t base;
} GdtPtr;

typedef struct __attribute__((packed)) {
    uint32_t prev;
    uint32_t esp0;
    uint32_t ss0;
    uint32_t esp1;
    uint32_t ss1;
    uint32_t esp2;
    uint32_t ss2;
    uint32_t cr3;
    uint32_t eip;
    uint32_t eflags;
    uint32_t eax;
    uint32_t ecx;
    uint32_t edx;
    uint32_t ebx;
    uint32_t esp;
    uint32_t ebp;
    uint32_t esi;
    uint32_t edi;
    uint32_t es;
    uint32_t cs;
    uint32_t ss;
    uint32_t ds;
    uint32_t fs;
    uint32_t gs;
    uint32_t ldt;
    uint16_t trap;
    uint16_t iomap_base;
} Tss;

static GdtEntry gdt[6];
static Tss tss;

static void set_entry(int i, uint32_t base, uint32_t limit, uint8_t access, uint8_t gran) {
    gdt[i].limit_lo = (uint16_t)(limit & 0xFFFFu);
    gdt[i].base_lo = (uint16_t)(base & 0xFFFFu);
    gdt[i].base_mid = (uint8_t)((base >> 16) & 0xFFu);
    gdt[i].access = access;
    gdt[i].gran = (uint8_t)(((limit >> 16) & 0x0Fu) | (gran & 0xF0u));
    gdt[i].base_hi = (uint8_t)((base >> 24) & 0xFFu);
}

void tss_set_kernel_stack(uint32_t esp0) {
    tss.esp0 = esp0;
}

void gdt_init(void) {
    memset(&tss, 0, sizeof tss);
    tss.ss0 = SEL_KDATA;
    tss.esp0 = 0x90000;
    tss.iomap_base = (uint16_t)sizeof tss;

    set_entry(0, 0, 0, 0, 0);
    set_entry(1, 0, 0xFFFFF, 0x9A, 0xC0);
    set_entry(2, 0, 0xFFFFF, 0x92, 0xC0);
    set_entry(3, 0, 0xFFFFF, 0xFA, 0xC0);
    set_entry(4, 0, 0xFFFFF, 0xF2, 0xC0);
    set_entry(5, (uint32_t)(uintptr_t)&tss, (uint32_t)sizeof tss - 1, 0x89, 0x00);

    GdtPtr ptr = {(uint16_t)(sizeof gdt - 1), (uint32_t)(uintptr_t)gdt};
    __asm__ volatile(
        "lgdt %0\n"
        "ljmp %1, $1f\n"
        "1:\n"
        "mov %2, %%ax\n"
        "mov %%ax, %%ds\n"
        "mov %%ax, %%es\n"
        "mov %%ax, %%fs\n"
        "mov %%ax, %%gs\n"
        "mov %%ax, %%ss\n"
        :
        : "m"(ptr), "i"(SEL_KCODE), "i"(SEL_KDATA)
        : "eax", "memory");
    __asm__ volatile("ltr %%ax" : : "a"((uint16_t)SEL_TSS));
}
