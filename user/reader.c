#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    char buf[96];
    int n = sys_fread("/data/note.txt", buf, (int)sizeof buf - 1, 0);
    if (n < 0) {
        u_puts("reader: no note\n");
        u_exit(1);
    }
    buf[n] = '\0';
    u_puts("note: ");
    u_puts(buf);
    u_puts("\n");
    u_exit(0);
}
