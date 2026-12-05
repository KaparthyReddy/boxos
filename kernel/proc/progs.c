#include "proc/progs.h"

#include "lib/string.h"

#define DECLARE_PROG(n)                          \
    extern const uint8_t _binary_##n##_bin_start[]; \
    extern const uint8_t _binary_##n##_bin_end[];
PROG_LIST(DECLARE_PROG)

#define PROG_ENTRY(n) {#n, _binary_##n##_bin_start, _binary_##n##_bin_end},
static const Program programs[] = {
    PROG_LIST(PROG_ENTRY)
};

const Program *prog_find(const char *name) {
    for (size_t i = 0; i < sizeof programs / sizeof programs[0]; i++) {
        if (strcmp(programs[i].name, name) == 0) {
            return &programs[i];
        }
    }
    return NULL;
}

size_t prog_count(void) {
    return sizeof programs / sizeof programs[0];
}

const Program *prog_at(size_t index) {
    return index < prog_count() ? &programs[index] : NULL;
}
