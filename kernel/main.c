#include <stdint.h>

#include "arch/io.h"
#include "bootinfo.h"
#include "console.h"
#include "lib/printf.h"
#include "qemu.h"
#include "test/selftest.h"

#define BOXOS_VERSION "0.1.0"
#define KERNEL_BASE 0x10000u

extern char __kernel_end[];

void kernel_main(void) {
    console_init();
    kprintf("boxos %s\n", BOXOS_VERSION);
    kprintf("kernel image: %u KB\n", ((uint32_t)(uintptr_t)__kernel_end - KERNEL_BASE) / 1024u);
    bootinfo_print();
    kprintf("usable memory: %u KB\n", bootinfo_usable_kb());

#ifdef BOX_SELFTEST
    int failures = selftest_run();
    qemu_exit(failures != 0 ? QEMU_EXIT_FAIL : QEMU_EXIT_OK);
#endif

    kprintf("boot complete\n");
    cpu_halt_forever();
}
