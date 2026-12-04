#ifndef BOXOS_PANIC_H
#define BOXOS_PANIC_H

__attribute__((noreturn, format(printf, 1, 2))) void kpanic(const char *fmt, ...);

#endif
