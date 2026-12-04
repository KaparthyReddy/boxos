#ifndef BOXOS_ARCH_PIC_H
#define BOXOS_ARCH_PIC_H

#include <stdbool.h>

void pic_init(void);
void pic_mask(int irq);
void pic_unmask(int irq);
void pic_eoi(int irq);
bool pic_handle_spurious(int irq);

#endif
