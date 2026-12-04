#ifndef BOXOS_BOOTINFO_H
#define BOXOS_BOOTINFO_H

#include <stdint.h>

#define BOOTINFO_ADDR 0x5000
#define BOOTINFO_MAX_ENTRIES 64
#define E820_USABLE 1

typedef struct __attribute__((packed)) {
    uint32_t base_lo;
    uint32_t base_hi;
    uint32_t len_lo;
    uint32_t len_hi;
    uint32_t type;
    uint32_t acpi;
} E820Entry;

typedef struct __attribute__((packed)) {
    uint32_t e820_count;
    uint32_t boot_drive;
    uint32_t reserved[2];
    E820Entry entries[BOOTINFO_MAX_ENTRIES];
} BootInfo;

const BootInfo *bootinfo(void);
uint32_t bootinfo_usable_kb(void);
void bootinfo_print(void);

#endif
