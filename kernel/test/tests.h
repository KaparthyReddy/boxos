#ifndef BOXOS_TEST_TESTS_H
#define BOXOS_TEST_TESTS_H

#define TEST_LIST(X)    \
    X(test_string)      \
    X(test_printf)      \
    X(test_bootinfo)    \
    X(test_gdt)         \
    X(test_isr_table)   \
    X(test_pic)         \
    X(test_exceptions)  \
    X(test_timer)       \
    X(test_keyboard)

#endif
