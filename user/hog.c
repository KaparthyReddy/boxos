#include "ulib.h"

__attribute__((section(".text.start"))) void _start(void) {
    for (;;) {
        __asm__ volatile("");
    }
}
