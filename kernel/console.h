#ifndef BOXOS_CONSOLE_H
#define BOXOS_CONSOLE_H

void console_init(void);
void console_putc(char c);
int console_try_getc(void);
int console_getc(void);

#endif
