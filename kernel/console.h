#ifndef BOXOS_CONSOLE_H
#define BOXOS_CONSOLE_H

#include <stddef.h>

void console_init(void);
void console_putc(char c);
int console_try_getc(void);
int console_getc(void);
void console_capture_begin(char *buf, size_t size);
size_t console_capture_end(void);

#endif
