#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    if (sys_write(1, (const void *)0xC0000000u, 16) != -1) {
        u_exit(1);
    }
    if (sys_write(1, (const void *)0x50000000u, 16) != -1) {
        u_exit(2);
    }
    if (sys_write(1, (const void *)0x1000u, 16) != -1) {
        u_exit(3);
    }
    if (sys_call(999, 0, 0, 0) != -1) {
        u_exit(4);
    }
    if (sys_sbrk(-1) != -1) {
        u_exit(5);
    }
    u_exit(0);
}
