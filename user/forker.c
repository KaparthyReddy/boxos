#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    int pids[6];
    int spawned = 0;
    for (int i = 0; i < 6; i++) {
        int pid = sys_spawn("sleeper");
        if (pid < 0) {
            break;
        }
        pids[spawned++] = pid;
    }
    u_puts("forker: spawned ");
    u_putint(spawned);
    u_puts("\n");
    for (int i = 0; i < spawned; i++) {
        sys_wait(pids[i], 0);
    }
    u_exit(spawned);
}
