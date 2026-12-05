#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    int t0 = sys_ticks();
    sys_sleep(5);
    int t1 = sys_ticks();
    u_exit(t1 - t0 >= 5 ? 0 : 1);
}
