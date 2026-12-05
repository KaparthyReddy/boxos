#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    volatile unsigned acc = 0;
    for (unsigned i = 0; i < 30000000u; i++) {
        acc += i;
    }
    u_exit(42);
}
