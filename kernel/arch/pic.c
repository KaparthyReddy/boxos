#include "arch/pic.h"

#include <stdint.h>

#include "arch/io.h"

#define PIC1_CMD 0x20
#define PIC1_DATA 0x21
#define PIC2_CMD 0xA0
#define PIC2_DATA 0xA1
#define PIC_EOI 0x20

void pic_init(void) {
    outb(PIC1_CMD, 0x11);
    io_wait();
    outb(PIC2_CMD, 0x11);
    io_wait();
    outb(PIC1_DATA, 0x20);
    io_wait();
    outb(PIC2_DATA, 0x28);
    io_wait();
    outb(PIC1_DATA, 0x04);
    io_wait();
    outb(PIC2_DATA, 0x02);
    io_wait();
    outb(PIC1_DATA, 0x01);
    io_wait();
    outb(PIC2_DATA, 0x01);
    io_wait();
    outb(PIC1_DATA, 0xFB);
    outb(PIC2_DATA, 0xFF);
}

void pic_mask(int irq) {
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    int bit = irq < 8 ? irq : irq - 8;
    outb(port, (uint8_t)(inb(port) | (1u << bit)));
}

void pic_unmask(int irq) {
    uint16_t port = irq < 8 ? PIC1_DATA : PIC2_DATA;
    int bit = irq < 8 ? irq : irq - 8;
    outb(port, (uint8_t)(inb(port) & ~(1u << bit)));
}

void pic_eoi(int irq) {
    if (irq >= 8) {
        outb(PIC2_CMD, PIC_EOI);
    }
    outb(PIC1_CMD, PIC_EOI);
}

bool pic_handle_spurious(int irq) {
    if (irq == 7) {
        outb(PIC1_CMD, 0x0B);
        return (inb(PIC1_CMD) & 0x80) == 0;
    }
    if (irq == 15) {
        outb(PIC2_CMD, 0x0B);
        if ((inb(PIC2_CMD) & 0x80) == 0) {
            outb(PIC1_CMD, PIC_EOI);
            return true;
        }
    }
    return false;
}
