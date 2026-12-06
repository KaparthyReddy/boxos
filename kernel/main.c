#include <stdint.h>

#include "arch/gdt.h"
#include "arch/idt.h"
#include "arch/io.h"
#include "arch/keyboard.h"
#include "arch/pic.h"
#include "arch/pit.h"
#include "bootinfo.h"
#include "box/box.h"
#include "console.h"
#include "fs/images.h"
#include "lib/printf.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "proc/process.h"
#include "proc/syscall.h"
#include "qemu.h"
#include "shell/shell.h"
#include "test/selftest.h"

#define BOXOS_VERSION "0.1.0"
#define KERNEL_BASE 0x10000u
#define TIMER_HZ 100u

extern char __kernel_end[];

void kernel_main(void) {
    console_init();
    kprintf("\nboxos %s\n", BOXOS_VERSION);
    kprintf("kernel image: %u KB\n", ((uint32_t)(uintptr_t)__kernel_end - KERNEL_BASE) / 1024u);
    bootinfo_print();
    kprintf("usable memory: %u KB\n", bootinfo_usable_kb());

    gdt_init();
    idt_init();
    pic_init();
    pit_init(TIMER_HZ);
    keyboard_init();

    pmm_init();
    vmm_init();
    heap_init();
    HeapStats hs;
    heap_stats(&hs);
    kprintf("memory: %u KB free of %u KB, paging on, kernel heap %u KB\n",
            pmm_free_frames() * 4u, pmm_usable_frames() * 4u, hs.total / 1024u);

    images_report();

    proc_init();
    syscall_init();
    box_init();

    __asm__ volatile("sti");
    kprintf("interrupts enabled (timer %u Hz)\n", pit_frequency());

#ifdef BOX_SELFTEST
    int failures = selftest_run();
    qemu_exit(failures != 0 ? QEMU_EXIT_FAIL : QEMU_EXIT_OK);
#endif

    kprintf("boot complete\n");
    shell_run();
}
