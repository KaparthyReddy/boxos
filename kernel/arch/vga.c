#include "arch/vga.h"

#include <stdint.h>

#include "arch/io.h"

#define VGA_COLS 80
#define VGA_ROWS 25
#define VGA_MEMORY ((volatile uint16_t *)0xB8000)
#define VGA_ATTR 0x0700u

static int cur_row;
static int cur_col;

static void update_cursor(void) {
    uint16_t pos = (uint16_t)(cur_row * VGA_COLS + cur_col);
    outb(0x3D4, 0x0F);
    outb(0x3D5, (uint8_t)(pos & 0xFF));
    outb(0x3D4, 0x0E);
    outb(0x3D5, (uint8_t)(pos >> 8));
}

void vga_init(void) {
    volatile uint16_t *mem = VGA_MEMORY;
    for (int i = 0; i < VGA_ROWS * VGA_COLS; i++) {
        mem[i] = (uint16_t)(VGA_ATTR | ' ');
    }
    cur_row = 0;
    cur_col = 0;
    update_cursor();
}

static void scroll(void) {
    volatile uint16_t *mem = VGA_MEMORY;
    for (int i = 0; i < (VGA_ROWS - 1) * VGA_COLS; i++) {
        mem[i] = mem[i + VGA_COLS];
    }
    for (int i = (VGA_ROWS - 1) * VGA_COLS; i < VGA_ROWS * VGA_COLS; i++) {
        mem[i] = (uint16_t)(VGA_ATTR | ' ');
    }
}

void vga_putc(char c) {
    volatile uint16_t *mem = VGA_MEMORY;
    if (c == '\n') {
        cur_col = 0;
        cur_row++;
    } else if (c == '\r') {
        cur_col = 0;
    } else if (c == '\t') {
        cur_col = (cur_col + 8) & ~7;
    } else if (c == '\b') {
        if (cur_col > 0) {
            cur_col--;
            mem[cur_row * VGA_COLS + cur_col] = (uint16_t)(VGA_ATTR | ' ');
        }
    } else {
        mem[cur_row * VGA_COLS + cur_col] = (uint16_t)(VGA_ATTR | (uint8_t)c);
        cur_col++;
    }
    if (cur_col >= VGA_COLS) {
        cur_col = 0;
        cur_row++;
    }
    while (cur_row >= VGA_ROWS) {
        scroll();
        cur_row--;
    }
    update_cursor();
}
