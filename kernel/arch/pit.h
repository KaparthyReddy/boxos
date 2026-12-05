#ifndef BOXOS_ARCH_PIT_H
#define BOXOS_ARCH_PIT_H

#include <stdint.h>

struct TrapFrame;
typedef void (*PitHook)(struct TrapFrame *tf);

void pit_init(uint32_t hz);
void pit_set_hook(PitHook hook);
uint32_t pit_ticks(void);
uint32_t pit_frequency(void);

#endif
