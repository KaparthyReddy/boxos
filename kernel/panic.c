#include "panic.h"

#include <stdarg.h>

#include "arch/io.h"
#include "lib/printf.h"
#include "qemu.h"

void kpanic(const char *fmt, ...) {
    va_list ap;
    kprintf("\nKERNEL PANIC: ");
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
    kprintf("\n");
    qemu_exit(QEMU_EXIT_PANIC);
    cpu_halt_forever();
}
