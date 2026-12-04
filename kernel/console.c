#include "console.h"

#include "arch/serial.h"
#include "arch/vga.h"

void console_init(void) {
    serial_init();
    vga_init();
}

void console_putc(char c) {
    vga_putc(c);
    if (c == '\n') {
        serial_putc('\r');
    }
    serial_putc(c);
}
