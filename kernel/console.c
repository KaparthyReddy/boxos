#include "console.h"

#include "arch/keyboard.h"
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

int console_try_getc(void) {
    int c = keyboard_read();
    if (c >= 0) {
        return c;
    }
    c = serial_read();
    if (c == '\r') {
        return '\n';
    }
    if (c == 0x7F) {
        return '\b';
    }
    return c;
}

int console_getc(void) {
    for (;;) {
        int c = console_try_getc();
        if (c >= 0) {
            return c;
        }
        __asm__ volatile("hlt");
    }
}
