#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    char path[80];
    int n = sys_args(path, sizeof path);
    if (n <= 0) {
        path[0] = '/';
        path[1] = '\0';
    }
    char name[32];
    int count = 0;
    for (int i = 0; i < 64; i++) {
        int type = sys_readdir(path, i, name, sizeof name);
        if (type < 0) {
            u_puts("lister: error\n");
            u_exit(100);
        }
        if (type == 0) {
            break;
        }
        u_puts(name);
        if (type == 2) {
            u_puts("/");
        }
        u_puts("\n");
        count++;
    }
    u_exit(count);
}
