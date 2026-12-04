#ifndef BOXOS_ARCH_SERIAL_H
#define BOXOS_ARCH_SERIAL_H

#include <stdbool.h>

void serial_init(void);
void serial_putc(char c);
bool serial_can_read(void);
int serial_read(void);

#endif
