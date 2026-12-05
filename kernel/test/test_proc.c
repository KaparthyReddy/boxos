#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "console.h"
#include "mm/pmm.h"
#include "proc/process.h"
#include "test/check.h"

static char capture[2048];
static uint32_t baseline_frames;

static bool contains(const char *hay, const char *needle) {
    size_t n = strlen(needle);
    for (size_t i = 0; hay[i] != '\0'; i++) {
        if (strncmp(hay + i, needle, n) == 0) {
            return true;
        }
    }
    return false;
}

static int run_prog(const char *name, int *code) {
    int pid = proc_spawn_user(name, 0);
    if (pid < 0) {
        return -100;
    }
    int c = -1;
    if (proc_wait(pid, &c) != pid) {
        return -101;
    }
    *code = c;
    return 0;
}

void test_proc_begin(void) {
    proc_reap_detached();
    baseline_frames = pmm_free_frames();
    CHECK_INT(proc_count(), 0);
    CHECK_INT(current->pid, 0);
}

void test_user_hello(void) {
    int code = -1;
    console_capture_begin(capture, sizeof capture);
    CHECK_INT(run_prog("hello", &code), 0);
    console_capture_end();
    CHECK_INT(code, 0);
    CHECK(contains(capture, "hello from ring 3"));
}

void test_user_crash(void) {
    int code = 0;
    console_capture_begin(capture, sizeof capture);
    CHECK_INT(run_prog("crasher", &code), 0);
    console_capture_end();
    CHECK_INT(code, -11);
    CHECK(contains(capture, "about to crash"));
    CHECK(contains(capture, "killed: exception 14"));
    CHECK(contains(capture, "addr=00000000"));
}

void test_user_preempt(void) {
    uint32_t before = sched_switches();
    int a = proc_spawn_user("spinner", 0);
    int b = proc_spawn_user("spinner", 0);
    CHECK(a > 0 && b > 0 && a != b);
    int ca = -1;
    int cb = -1;
    CHECK_INT(proc_wait(a, &ca), a);
    CHECK_INT(proc_wait(b, &cb), b);
    CHECK_INT(ca, 42);
    CHECK_INT(cb, 42);
    CHECK(sched_switches() - before >= 4);
}

void test_user_sleep(void) {
    int code = -1;
    CHECK_INT(run_prog("sleeper", &code), 0);
    CHECK_INT(code, 0);
}

void test_user_spawn(void) {
    int code = -1;
    console_capture_begin(capture, sizeof capture);
    CHECK_INT(run_prog("spawner", &code), 0);
    console_capture_end();
    CHECK_INT(code, 0);
    CHECK(contains(capture, "hello from ring 3"));
}

void test_user_sbrk(void) {
    int code = -1;
    uint32_t before = pmm_free_frames();
    CHECK_INT(run_prog("memhog", &code), 0);
    CHECK_INT(code, 0);
    CHECK_INT(pmm_free_frames(), before);
}

void test_user_badcall(void) {
    int code = -1;
    CHECK_INT(run_prog("badcall", &code), 0);
    CHECK_INT(code, 0);
}

static volatile int kt_counter;

static void kt_main(void *arg) {
    (void)arg;
    kt_counter += 5;
}

void test_kthread(void) {
    kt_counter = 0;
    int pid = proc_spawn_kthread("kt", kt_main, NULL, 0);
    CHECK(pid > 0);
    int code = -1;
    CHECK_INT(proc_wait(pid, &code), pid);
    CHECK_INT(code, 0);
    CHECK_INT(kt_counter, 5);
}

void test_proc_errors(void) {
    int code = 0;
    CHECK_INT(proc_spawn_user("no-such-program", 0), -1);
    CHECK_INT(proc_wait(9999, &code), -1);
    CHECK_INT(proc_wait(-1, &code), -1);
    CHECK(proc_find(9999) == NULL);
    CHECK(proc_find(0) != NULL);
}

void test_proc_end(void) {
    proc_reap_detached();
    CHECK_INT(proc_count(), 0);
    CHECK_INT(pmm_free_frames(), baseline_frames);
}
