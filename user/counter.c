#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    int pid = sys_getpid();
    for (int i = 0; i < 5; i++) {
        u_puts("counter ");
        u_putint(pid);
        u_puts(": ");
        u_putint(i);
        u_puts("\n");
        sys_sleep(20);
    }
    u_exit(0);
}
