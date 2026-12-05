#include "console.h"

#include "arch/keyboard.h"
#include "arch/serial.h"
#include "arch/vga.h"

static char *capture_buf;
static size_t capture_size;
static size_t capture_len;

void console_init(void) {
    serial_init();
    vga_init();
}

void console_capture_begin(char *buf, size_t size) {
    capture_buf = buf;
    capture_size = size;
    capture_len = 0;
    if (buf != NULL && size > 0) {
        buf[0] = '\0';
    }
}

size_t console_capture_end(void) {
    capture_buf = NULL;
    return capture_len;
}

void console_putc(char c) {
    if (capture_buf != NULL && capture_len + 1 < capture_size) {
        capture_buf[capture_len++] = c;
        capture_buf[capture_len] = '\0';
    }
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
