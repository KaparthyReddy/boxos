#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    u_puts("hello from ring 3\n");
    u_exit(0);
}
