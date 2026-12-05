#ifndef BOXOS_USER_ULIB_H
#define BOXOS_USER_ULIB_H

#include <stddef.h>
#include <stdint.h>

#include "proc/sysnums.h"

static inline int sys_call(int n, int a, int b, int c) {
    int r;
    __asm__ volatile("int $0x80" : "=a"(r) : "a"(n), "b"(a), "c"(b), "d"(c) : "memory");
    return r;
}

static inline int sys_write(int fd, const void *buf, unsigned len) {
    return sys_call(SYS_WRITE, fd, (int)(uintptr_t)buf, (int)len);
}

static inline __attribute__((noreturn)) void u_exit(int code) {
    sys_call(SYS_EXIT, code, 0, 0);
    for (;;) {
    }
}

static inline int sys_getpid(void) { return sys_call(SYS_GETPID, 0, 0, 0); }
static inline void sys_yield(void) { sys_call(SYS_YIELD, 0, 0, 0); }
static inline void sys_sleep(int ticks) { sys_call(SYS_SLEEP, ticks, 0, 0); }
static inline int sys_ticks(void) { return sys_call(SYS_TICKS, 0, 0, 0); }
static inline int sys_sbrk(int delta) { return sys_call(SYS_SBRK, delta, 0, 0); }
static inline int sys_spawn(const char *name) {
    return sys_call(SYS_SPAWN, (int)(uintptr_t)name, 0, 0);
}
static inline int sys_wait(int pid, int *code) {
    return sys_call(SYS_WAIT, pid, (int)(uintptr_t)code, 0);
}

void u_puts(const char *s);
void u_putint(int v);

#endif
