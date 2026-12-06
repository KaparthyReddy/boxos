#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    unsigned acc = 0;
    for (unsigned i = 0; i < 30000000u; i++) {
        acc += i;
        __asm__ volatile("" : "+r"(acc));
    }
    u_exit(acc == 0xFFFFFFFFu ? 1 : 42);
}
