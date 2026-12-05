#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    u_puts("about to crash\n");
    *(volatile int *)0 = 1;
    u_exit(0);
}
