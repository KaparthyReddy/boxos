#ifndef BOXOS_ARCH_KEYBOARD_H
#define BOXOS_ARCH_KEYBOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    bool shift;
    bool caps;
    bool ctrl;
    bool extended;
} KbState;

char keyboard_translate(KbState *st, uint8_t scancode);
void keyboard_init(void);
int keyboard_read(void);

#endif
