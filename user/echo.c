#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    char buf[80];
    int n = sys_args(buf, sizeof buf);
    if (n < 0) {
        u_exit(1);
    }
    u_puts(buf);
    u_puts("\n");
    u_exit(0);
}
