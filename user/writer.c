#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    char text[80];
    int n = sys_args(text, sizeof text);
    if (n <= 0) {
        const char *fallback = "default note";
        n = (int)u_strlen(fallback);
        for (int i = 0; i <= n; i++) {
            text[i] = fallback[i];
        }
    }
    sys_mkdir("/data");
    sys_ftrunc("/data/note.txt", 0);
    int w = sys_fwrite("/data/note.txt", text, n, 0);
    if (w != n) {
        u_puts("writer: write failed\n");
        u_exit(1);
    }
    u_puts("wrote ");
    u_putint(w);
    u_puts(" bytes\n");
    u_exit(0);
}
