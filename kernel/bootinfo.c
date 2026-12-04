#include "bootinfo.h"

#include "lib/printf.h"

static const char *type_name(uint32_t type) {
    switch (type) {
    case 1:
        return "usable";
    case 2:
        return "reserved";
    case 3:
        return "ACPI reclaimable";
    case 4:
        return "ACPI NVS";
    case 5:
        return "bad";
    default:
        return "unknown";
    }
}

const BootInfo *bootinfo(void) {
    return (const BootInfo *)BOOTINFO_ADDR;
}

uint32_t bootinfo_usable_kb(void) {
    const BootInfo *bi = bootinfo();
    uint32_t kb = 0;
    for (uint32_t i = 0; i < bi->e820_count && i < BOOTINFO_MAX_ENTRIES; i++) {
        const E820Entry *e = &bi->entries[i];
        if (e->type == E820_USABLE && e->base_hi == 0 && e->len_hi == 0) {
            kb += e->len_lo / 1024u;
        }
    }
    return kb;
}

void bootinfo_print(void) {
    const BootInfo *bi = bootinfo();
    kprintf("memory map (%u entries):\n", bi->e820_count);
    for (uint32_t i = 0; i < bi->e820_count && i < BOOTINFO_MAX_ENTRIES; i++) {
        const E820Entry *e = &bi->entries[i];
        kprintf("  %08x%08x  %08x%08x  %s\n", e->base_hi, e->base_lo, e->len_hi, e->len_lo,
                type_name(e->type));
    }
}
