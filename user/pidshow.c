#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    u_puts("pid ");
    u_putint(sys_getpid());
    u_puts("\n");
    int child = sys_spawn("hello");
    u_puts("child ");
    u_putint(child);
    u_puts("\n");
    int code = -1;
    sys_wait(child, &code);
    u_puts("child exit ");
    u_putint(code);
    u_puts("\n");
    u_exit(0);
}
