#ifndef BOXOS_QEMU_H
#define BOXOS_QEMU_H

#include "arch/io.h"

#define QEMU_EXIT_OK 0
#define QEMU_EXIT_FAIL 1
#define QEMU_EXIT_PANIC 16

static inline void qemu_exit(int code) {
    outb(0xF4, (uint8_t)code);
}

#endif
