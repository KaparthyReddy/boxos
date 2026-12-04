#include "arch/keyboard.h"

#include "arch/io.h"
#include "arch/isr.h"
#include "arch/pic.h"

#define KB_BUF_SIZE 128u

static const char normal[58] = {
    0,   27,  '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b',
    '\t', 'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n',
    0,   'a', 's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`',
    0,   '\\', 'z', 'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,
    '*', 0,   ' ',
};

static const char shifted[58] = {
    0,   27,  '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', '\b',
    '\t', 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n',
    0,   'A', 'S', 'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~',
    0,   '|', 'Z', 'X', 'C', 'V', 'B', 'N', 'M', '<', '>', '?', 0,
    '*', 0,   ' ',
};

static KbState state;
static volatile uint8_t buffer[KB_BUF_SIZE];
static volatile uint32_t head;
static volatile uint32_t tail;

char keyboard_translate(KbState *st, uint8_t sc) {
    if (sc == 0xE0) {
        st->extended = true;
        return 0;
    }
    if (st->extended) {
        st->extended = false;
        return 0;
    }
    bool release = (sc & 0x80u) != 0;
    uint8_t key = (uint8_t)(sc & 0x7Fu);
    if (key == 0x2A || key == 0x36) {
        st->shift = !release;
        return 0;
    }
    if (key == 0x1D) {
        st->ctrl = !release;
        return 0;
    }
    if (release) {
        return 0;
    }
    if (key == 0x3A) {
        st->caps = !st->caps;
        return 0;
    }
    if (key >= sizeof normal) {
        return 0;
    }
    char base = normal[key];
    if (base == 0) {
        return 0;
    }
    char ch;
    if (base >= 'a' && base <= 'z') {
        bool upper = st->shift != st->caps;
        ch = upper ? (char)(base - 32) : base;
    } else {
        ch = st->shift ? shifted[key] : base;
    }
    if (st->ctrl && ((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z'))) {
        ch = (char)(ch & 0x1F);
    }
    return ch;
}

static void keyboard_irq(TrapFrame *tf) {
    (void)tf;
    uint8_t sc = inb(0x60);
    char ch = keyboard_translate(&state, sc);
    if (ch != 0) {
        uint32_t next = (head + 1u) % KB_BUF_SIZE;
        if (next != tail) {
            buffer[head] = (uint8_t)ch;
            head = next;
        }
    }
}

void keyboard_init(void) {
    while ((inb(0x64) & 1u) != 0) {
        (void)inb(0x60);
    }
    irq_register(1, keyboard_irq);
    pic_unmask(1);
}

int keyboard_read(void) {
    if (head == tail) {
        return -1;
    }
    uint8_t c = buffer[tail];
    tail = (tail + 1u) % KB_BUF_SIZE;
    return c;
}
