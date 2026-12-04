#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/gdt.h"
#include "arch/io.h"
#include "arch/isr.h"
#include "arch/keyboard.h"
#include "arch/pit.h"
#include "test/check.h"

void test_gdt(void) {
    uint16_t cs;
    uint16_t ds;
    uint16_t ss;
    uint16_t tr;
    __asm__ volatile("mov %%cs, %0" : "=r"(cs));
    __asm__ volatile("mov %%ds, %0" : "=r"(ds));
    __asm__ volatile("mov %%ss, %0" : "=r"(ss));
    __asm__ volatile("str %0" : "=r"(tr));
    CHECK_INT(cs, SEL_KCODE);
    CHECK_INT(ds, SEL_KDATA);
    CHECK_INT(ss, SEL_KDATA);
    CHECK_INT(tr, SEL_TSS);
    CHECK_INT(cs & 3, 0);
    CHECK_INT(SEL_UCODE & 3, 3);
    CHECK_INT(SEL_UDATA & 3, 3);
}

void test_isr_table(void) {
    bool all_set = true;
    for (int i = 0; i < 48; i++) {
        if (isr_stub_table[i] == 0) {
            all_set = false;
        }
    }
    CHECK(all_set);
    CHECK(isr_stub_table[0] != isr_stub_table[1]);
    CHECK(isr_stub_table[32] != isr_stub_table[33]);
    CHECK((uint32_t)(uintptr_t)isr_syscall != 0);
}

void test_pic(void) {
    uint8_t mask = inb(0x21);
    CHECK((mask & 0x01) == 0);
    CHECK((mask & 0x02) == 0);
    CHECK((mask & 0x04) == 0);
    CHECK((mask & 0x80) != 0);
    CHECK(inb(0xA1) == 0xFF);
}

static int seen_vector;
static uint32_t seen_eip;

static bool test_hook(TrapFrame *tf) {
    seen_vector = (int)tf->vector;
    seen_eip = tf->eip;
    if (tf->vector == 0) {
        tf->eip += 2;
        return true;
    }
    return tf->vector == 3;
}

void test_exceptions(void) {
    trap_set_exception_hook(test_hook);

    seen_vector = -1;
    __asm__ volatile("int3");
    CHECK_INT(seen_vector, 3);
    CHECK(seen_eip >= 0x10000u);

    seen_vector = -1;
    __asm__ volatile(
        "xor %%edx, %%edx\n"
        "mov $1, %%eax\n"
        "xor %%ebx, %%ebx\n"
        ".byte 0xf7, 0xf3\n"
        :
        :
        : "eax", "ebx", "edx", "memory");
    CHECK_INT(seen_vector, 0);

    seen_vector = -1;
    __asm__ volatile("int3");
    CHECK_INT(seen_vector, 3);

    trap_set_exception_hook(NULL);
}

void test_timer(void) {
    CHECK_INT(pit_frequency(), 100);
    uint32_t start = pit_ticks();
    uint32_t spins = 0;
    while (pit_ticks() - start < 10 && spins < 400000000u) {
        spins++;
    }
    CHECK(pit_ticks() - start >= 10);
}

void test_keyboard(void) {
    KbState st;
    memset(&st, 0, sizeof st);
    CHECK_INT(keyboard_translate(&st, 0x1E), 'a');
    CHECK_INT(keyboard_translate(&st, 0x9E), 0);
    CHECK_INT(keyboard_translate(&st, 0x2A), 0);
    CHECK_INT(keyboard_translate(&st, 0x1E), 'A');
    CHECK_INT(keyboard_translate(&st, 0x02), '!');
    CHECK_INT(keyboard_translate(&st, 0xAA), 0);
    CHECK_INT(keyboard_translate(&st, 0x02), '1');
    CHECK_INT(keyboard_translate(&st, 0x3A), 0);
    CHECK_INT(keyboard_translate(&st, 0x1E), 'A');
    CHECK_INT(keyboard_translate(&st, 0x02), '1');
    CHECK_INT(keyboard_translate(&st, 0x3A), 0);
    CHECK_INT(keyboard_translate(&st, 0x1E), 'a');
    CHECK_INT(keyboard_translate(&st, 0x1C), '\n');
    CHECK_INT(keyboard_translate(&st, 0x0E), '\b');
    CHECK_INT(keyboard_translate(&st, 0x39), ' ');
    CHECK_INT(keyboard_translate(&st, 0xE0), 0);
    CHECK_INT(keyboard_translate(&st, 0x48), 0);
    CHECK_INT(keyboard_translate(&st, 0x1D), 0);
    CHECK_INT(keyboard_translate(&st, 0x2E), 3);
    CHECK_INT(keyboard_translate(&st, 0x9D), 0);
    CHECK_INT(keyboard_translate(&st, 0x2E), 'c');
}
