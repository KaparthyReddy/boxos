#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    int pid = sys_spawn("hello");
    if (pid < 0) {
        u_exit(1);
    }
    int code = -1;
    if (sys_wait(pid, &code) != pid) {
        u_exit(2);
    }
    u_exit(code == 0 ? 0 : 3);
}
