#ifndef BOXOS_PROC_PROGS_H
#define BOXOS_PROC_PROGS_H

#include <stddef.h>
#include <stdint.h>

#define PROG_LIST(X) \
    X(hello)         \
    X(crasher)       \
    X(spinner)       \
    X(sleeper)       \
    X(memhog)        \
    X(badcall)       \
    X(spawner)       \
    X(counter)       \
    X(hog)           \
    X(echo)          \
    X(writer)        \
    X(reader)        \
    X(lister)        \
    X(forker)        \
    X(pidshow)

typedef struct {
    const char *name;
    const uint8_t *start;
    const uint8_t *end;
} Program;

const Program *prog_find(const char *name);
size_t prog_count(void);
const Program *prog_at(size_t index);

#endif
