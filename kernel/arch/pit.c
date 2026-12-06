#include "arch/pit.h"

#include <stddef.h>

#include "arch/io.h"
#include "arch/isr.h"
#include "arch/pic.h"

#define PIT_BASE_HZ 1193182u

static volatile uint32_t ticks;
static uint32_t current_hz;
static PitHook tick_hook;

static void pit_irq(TrapFrame *tf) {
    ticks++;
    if (tick_hook != NULL) {
        tick_hook(tf);
    }
}

void pit_set_hook(PitHook hook) {
    tick_hook = hook;
}

void pit_init(uint32_t hz) {
    if (hz < 19) {
        hz = 19;
    }
    if (hz > 1000) {
        hz = 1000;
    }
    current_hz = hz;
    uint32_t divisor = PIT_BASE_HZ / hz;
    outb(0x43, 0x36);
    outb(0x40, (uint8_t)(divisor & 0xFFu));
    outb(0x40, (uint8_t)((divisor >> 8) & 0xFFu));
    irq_register(0, pit_irq);
    pic_unmask(0);
}

uint32_t pit_ticks(void) {
    return ticks;
}

uint32_t pit_frequency(void) {
    return current_hz;
}
