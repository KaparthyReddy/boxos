#include "ulib.h"

unsigned u_strlen(const char *s) {
    unsigned n = 0;
    while (s[n] != '\0') {
        n++;
    }
    return n;
}

void u_puts(const char *s) {
    sys_write(1, s, u_strlen(s));
}

void u_putint(int v) {
    char buf[16];
    int i = 15;
    buf[i] = '\0';
    unsigned u = v < 0 ? 0u - (unsigned)v : (unsigned)v;
    do {
        buf[--i] = (char)('0' + u % 10u);
        u /= 10u;
    } while (u != 0);
    if (v < 0) {
        buf[--i] = '-';
    }
    u_puts(buf + i);
}
