#ifndef BOXOS_TEST_CHECK_H
#define BOXOS_TEST_CHECK_H

#include "lib/printf.h"
#include "lib/string.h"

extern int selftest_checks;
extern int selftest_failures;

#define CHECK(cond)                                                              \
    do {                                                                         \
        selftest_checks++;                                                       \
        if (!(cond)) {                                                           \
            selftest_failures++;                                                 \
            kprintf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);            \
        }                                                                        \
    } while (0)

#define CHECK_INT(actual, expected)                                              \
    do {                                                                         \
        int a_ = (int)(actual);                                                  \
        int e_ = (int)(expected);                                                \
        selftest_checks++;                                                       \
        if (a_ != e_) {                                                          \
            selftest_failures++;                                                 \
            kprintf("  FAIL %s:%d: expected %d, got %d\n", __FILE__, __LINE__,   \
                    e_, a_);                                                     \
        }                                                                        \
    } while (0)

#define CHECK_STR(actual, expected)                                              \
    do {                                                                         \
        const char *a_ = (actual);                                               \
        const char *e_ = (expected);                                             \
        selftest_checks++;                                                       \
        if (strcmp(a_, e_) != 0) {                                               \
            selftest_failures++;                                                 \
            kprintf("  FAIL %s:%d: expected \"%s\", got \"%s\"\n", __FILE__,     \
                    __LINE__, e_, a_);                                           \
        }                                                                        \
    } while (0)

#endif
