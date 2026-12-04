#include "test/selftest.h"

#include <stddef.h>

#include "test/check.h"
#include "test/tests.h"

int selftest_checks;
int selftest_failures;

#define DECLARE_TEST(name) void name(void);
TEST_LIST(DECLARE_TEST)

typedef struct {
    const char *name;
    void (*fn)(void);
} TestCase;

#define TEST_ENTRY(name) {#name, name},
static const TestCase tests[] = {
    TEST_LIST(TEST_ENTRY)
};

int selftest_run(void) {
    int count = (int)(sizeof tests / sizeof tests[0]);
    kprintf("selftest: running %d tests\n", count);
    for (int i = 0; i < count; i++) {
        int before = selftest_failures;
        tests[i].fn();
        kprintf("  %s %s\n", selftest_failures == before ? "ok  " : "FAIL", tests[i].name);
    }
    if (selftest_failures != 0) {
        kprintf("SELFTEST FAILED: %d of %d checks failed\n", selftest_failures, selftest_checks);
    } else {
        kprintf("SELFTEST PASSED: %d checks\n", selftest_checks);
    }
    return selftest_failures;
}
