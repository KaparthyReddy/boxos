#include "ulib.h"

#define PAGES 64
#define BYTES (PAGES * 4096)

__attribute__((section(".text.start"))) void _start(void) {
    volatile unsigned char *p = (volatile unsigned char *)(uintptr_t)sys_sbrk(BYTES);
    if ((int)(uintptr_t)p == -1) {
        u_exit(2);
    }
    for (unsigned i = 0; i < BYTES; i++) {
        p[i] = (unsigned char)((i * 31u) >> 3);
    }
    for (unsigned i = 0; i < BYTES; i++) {
        if (p[i] != (unsigned char)((i * 31u) >> 3)) {
            u_exit(1);
        }
    }
    u_exit(0);
}
