#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/pit.h"
#include "box/box.h"
#include "box/errors.h"
#include "box/registry.h"
#include "fs/overlay.h"
#include "fs/ramfs.h"
#include "fs/vfs.h"
#include "lib/printf.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "proc/process.h"
#include "test/check.h"

static uint32_t base_frames;
static uint32_t base_heap;

static uint32_t heap_used_now(void) {
    HeapStats s;
    heap_stats(&s);
    return s.used;
}

static bool wait_exit(Box *b) {
    return box_wait_exit(b, 800);
}

static bool log_has(const Box *b, const char *needle) {
    size_t n = strlen(needle);
    for (uint32_t i = 0; b->log != NULL && i + n <= b->log_len; i++) {
        if (memcmp(b->log + i, needle, n) == 0) {
            return true;
        }
    }
    return false;
}

static void pause_ticks(uint32_t ticks) {
    uint32_t start = pit_ticks();
    while (pit_ticks() - start < ticks) {
        sched_idle_hlt();
    }
}

static Box *new_box(const char *image, const char *name, const BoxLimits *lim) {
    BoxLimits none;
    memset(&none, 0, sizeof none);
    int err = 0;
    return box_create(image, name, lim != NULL ? lim : &none, &err);
}

static int run_and_wait(Box *b, const char *prog, const char *args) {
    int r = box_spawn(b, prog, args, -1, NULL);
    if (r != 0) {
        return r;
    }
    return wait_exit(b) ? 0 : -999;
}

static bool file_is(Fs *fs, const char *path, const char *expected) {
    uint8_t *data = NULL;
    uint32_t size = 0;
    if (vfs_read_all(fs, path, &data, &size) != 0) {
        return false;
    }
    bool ok = size == strlen(expected) && memcmp(data, expected, size) == 0;
    kfree(data);
    return ok;
}

void test_box_begin(void) {
    proc_reap_detached();
    base_frames = pmm_free_frames();
    base_heap = heap_used_now();
    CHECK_INT(box_count(), 0);
}

void test_registry_names(void) {
    CHECK(registry_name_ok("web"));
    CHECK(registry_name_ok("my-image_1.2"));
    CHECK(!registry_name_ok(""));
    CHECK(!registry_name_ok(".hidden"));
    CHECK(!registry_name_ok("has space"));
    CHECK(!registry_name_ok("slash/name"));
    CHECK(!registry_name_ok("abcdefghijklmnopqrstuvwxyz"));
    CHECK(registry_name_ok("abcdefghijklmnopqrstuvw"));
    CHECK(registry_exists("base"));
    CHECK(registry_exists("tiny"));
    CHECK(!registry_exists("nosuch"));
    CHECK(registry_is_builtin("base"));
    ImageInfo info;
    CHECK(registry_info(0, &info));
    CHECK(info.builtin);
    CHECK(info.files > 0);
    CHECK(!registry_info(2, &info));
    CHECK(!registry_info(-1, &info));
}

void test_box_basic(void) {
    int err = 0;
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    Box *b = box_create("base", NULL, &lim, &err);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(err, 0);
    CHECK(b->id > 0);
    CHECK(strncmp(b->name, "box", 3) == 0);
    CHECK_STR(b->image, "base");
    CHECK_INT(b->state, BOX_RUNNING);
    CHECK_INT(b->live, 0);

    int pid = 0;
    CHECK_INT(box_spawn(b, "hello", NULL, -1, &pid), 0);
    CHECK(pid > 0);
    CHECK_INT(b->live, 1);
    CHECK(wait_exit(b));
    CHECK_INT(b->state, BOX_EXITED);
    CHECK_INT(b->live, 0);
    CHECK(b->init_done);
    CHECK_INT(b->init_code, 0);
    CHECK_INT(b->mem_pages, 0);
    CHECK(log_has(b, "hello from ring 3"));
    CHECK_STR(b->command, "hello");

    CHECK_INT(run_and_wait(b, "hello", NULL), 0);
    CHECK_INT(b->state, BOX_EXITED);
    CHECK_INT(box_spawn(NULL, "hello", NULL, -1, NULL), BOX_ENORUN);
    CHECK_INT(box_remove(b), 0);
    CHECK_INT(box_count(), 0);
}

void test_box_create_errors(void) {
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    int err = 0;
    Box *a = box_create("base", "web", &lim, &err);
    CHECK(a != NULL);
    if (a == NULL) {
        return;
    }
    CHECK(box_create("base", "web", &lim, &err) == NULL);
    CHECK_INT(err, BOX_ENAME);
    CHECK(box_create("base", "bad name", &lim, &err) == NULL);
    CHECK_INT(err, BOX_ENAME);
    CHECK(box_create("base", "123", &lim, &err) == NULL);
    CHECK_INT(err, BOX_ENAME);
    CHECK(box_create("nosuch", NULL, &lim, &err) == NULL);
    CHECK_INT(err, BOX_ENOIMAGE);

    char idstr[16];
    ksnprintf(idstr, sizeof idstr, "%d", a->id);
    CHECK(box_find("web") == a);
    CHECK(box_find(idstr) == a);
    CHECK(box_find("nope") == NULL);
    CHECK(box_find("99999") == NULL);

    Box *many[BOX_MAX];
    int n = 0;
    many[n++] = a;
    while (n < BOX_MAX) {
        Box *b = box_create("tiny", NULL, &lim, &err);
        CHECK(b != NULL);
        if (b == NULL) {
            break;
        }
        many[n++] = b;
    }
    CHECK(box_create("tiny", NULL, &lim, &err) == NULL);
    CHECK_INT(err, BOX_ENOSLOT);
    for (int i = 0; i < n; i++) {
        CHECK_INT(box_remove(many[i]), 0);
    }
    CHECK_INT(box_count(), 0);
}

void test_box_pid_namespace(void) {
    Box *a = new_box("base", "pid-a", NULL);
    Box *b = new_box("base", "pid-b", NULL);
    CHECK(a != NULL && b != NULL);
    if (a == NULL || b == NULL) {
        return;
    }
    CHECK_INT(box_spawn(a, "pidshow", NULL, -1, NULL), 0);
    CHECK_INT(box_spawn(b, "pidshow", NULL, -1, NULL), 0);
    CHECK(wait_exit(a));
    CHECK(wait_exit(b));
    CHECK(log_has(a, "pid 1\n"));
    CHECK(log_has(a, "child 2\n"));
    CHECK(log_has(a, "hello from ring 3\n"));
    CHECK(log_has(a, "child exit 0\n"));
    CHECK(log_has(b, "pid 1\n"));
    CHECK(log_has(b, "child 2\n"));
    CHECK_INT(a->init_code, 0);
    CHECK(a->init_pid != b->init_pid);
    CHECK_INT(box_remove(a), 0);
    CHECK_INT(box_remove(b), 0);
}

void test_box_mount_namespace(void) {
    Box *a = new_box("base", "ns-a", NULL);
    Box *b = new_box("base", "ns-b", NULL);
    Box *t = new_box("tiny", "ns-t", NULL);
    CHECK(a != NULL && b != NULL && t != NULL);
    if (a == NULL || b == NULL || t == NULL) {
        return;
    }
    CHECK_INT(run_and_wait(a, "writer", "alpha note"), 0);
    CHECK(log_has(a, "wrote 10 bytes"));
    CHECK_INT(run_and_wait(a, "reader", NULL), 0);
    CHECK(log_has(a, "note: alpha note\n"));
    CHECK_INT(a->init_code, 0);

    CHECK_INT(run_and_wait(b, "reader", NULL), 0);
    CHECK(log_has(b, "reader: no note\n"));
    CHECK_INT(b->init_code, 1);

    uint8_t *data = NULL;
    uint32_t size = 0;
    CHECK_INT(vfs_read_all(a->root, "/data/note.txt", &data, &size), 0);
    CHECK_INT(size, 10);
    CHECK(data != NULL && memcmp(data, "alpha note", 10) == 0);
    kfree(data);

    FsStat st;
    CHECK_INT(vfs_stat(b->root, "/data", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(box_host_root(), "/data/note.txt", &st), FS_ENOENT);
    Fs *fresh = NULL;
    CHECK_INT(registry_open("base", &fresh), 0);
    if (fresh != NULL) {
        CHECK_INT(vfs_stat(fresh, "/data", &st), FS_ENOENT);
        fs_put(fresh);
    }

    CHECK_INT(box_spawn(t, "hello", NULL, -1, NULL), FS_ENOENT);
    CHECK_INT(t->live, 0);

    CHECK_INT(box_remove(a), 0);
    CHECK_INT(box_remove(b), 0);
    CHECK_INT(box_remove(t), 0);
}

void test_box_fs_syscalls(void) {
    Box *b = new_box("base", "fsys", NULL);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(run_and_wait(b, "lister", NULL), 0);
    CHECK_INT(b->init_code, 5);
    CHECK(log_has(b, "bin/\n"));
    CHECK(log_has(b, "etc/\n"));
    CHECK(log_has(b, "greeting.txt\n"));
    CHECK(log_has(b, "home/\n"));
    CHECK(log_has(b, "tmp/\n"));
    CHECK(!log_has(b, "data/\n"));

    CHECK_INT(run_and_wait(b, "writer", "x y"), 0);
    CHECK(log_has(b, "wrote 3 bytes"));
    CHECK_INT(run_and_wait(b, "lister", NULL), 0);
    CHECK_INT(b->init_code, 6);
    CHECK(log_has(b, "data/\n"));

    CHECK_INT(run_and_wait(b, "lister", "/etc"), 0);
    CHECK_INT(b->init_code, 3);
    CHECK(log_has(b, "motd\n"));
    CHECK(log_has(b, "hostname\n"));
    CHECK(log_has(b, "os-release\n"));

    CHECK_INT(run_and_wait(b, "reader", NULL), 0);
    CHECK(log_has(b, "note: x y\n"));
    CHECK_INT(box_remove(b), 0);
}

void test_box_limits_mem(void) {
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    lim.mem_kb = 48;
    Box *a = new_box("base", "mem1", &lim);
    lim.mem_kb = 1024;
    Box *b = new_box("base", "mem2", &lim);
    CHECK(a != NULL && b != NULL);
    if (a == NULL || b == NULL) {
        return;
    }
    CHECK_INT(run_and_wait(a, "memhog", NULL), 0);
    CHECK_INT(a->init_code, 2);
    CHECK_INT(a->mem_pages, 0);
    CHECK_INT(run_and_wait(a, "hello", NULL), 0);
    CHECK_INT(a->init_code, 0);

    CHECK_INT(run_and_wait(b, "memhog", NULL), 0);
    CHECK_INT(b->init_code, 0);
    CHECK_INT(b->mem_pages, 0);
    CHECK_INT(box_remove(a), 0);
    CHECK_INT(box_remove(b), 0);
}

void test_box_limits_pids(void) {
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    lim.pids = 3;
    Box *b = new_box("base", "pids3", &lim);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(run_and_wait(b, "forker", NULL), 0);
    CHECK_INT(b->init_code, 2);
    CHECK(log_has(b, "forker: spawned 2\n"));
    CHECK_INT(box_remove(b), 0);

    lim.pids = 1;
    Box *c = new_box("base", "pids1", &lim);
    CHECK(c != NULL);
    if (c == NULL) {
        return;
    }
    CHECK_INT(box_spawn(c, "hello", NULL, -1, NULL), 0);
    CHECK_INT(box_spawn(c, "hello", NULL, -1, NULL), BOX_ELIMIT);
    CHECK_INT(c->live, 1);
    CHECK(wait_exit(c));
    CHECK_INT(run_and_wait(c, "hello", NULL), 0);
    CHECK_INT(c->init_code, 0);
    CHECK_INT(box_remove(c), 0);
}

void test_box_limits_cpu(void) {
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    lim.cpu_ticks = 15;
    Box *b = new_box("base", "cpu15", &lim);
    Box *c = new_box("base", "cpufree", NULL);
    CHECK(b != NULL && c != NULL);
    if (b == NULL || c == NULL) {
        return;
    }
    CHECK_INT(box_spawn(b, "hog", NULL, -1, NULL), 0);
    CHECK(wait_exit(b));
    CHECK(b->cpu_killed);
    CHECK_INT(b->init_code, -9);
    CHECK(b->cpu_ticks >= 15);
    CHECK(log_has(b, "cpu quota exceeded"));
    CHECK_INT(b->mem_pages, 0);

    CHECK_INT(run_and_wait(c, "spinner", NULL), 0);
    CHECK_INT(c->init_code, 42);
    CHECK(!c->cpu_killed);
    CHECK_INT(box_remove(b), 0);
    CHECK_INT(box_remove(c), 0);
}

void test_box_disk_quota(void) {
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    lim.disk_kb = 1;
    Box *b = new_box("base", "disk1", &lim);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    uint8_t *blob = kmalloc(2000);
    CHECK(blob != NULL);
    if (blob == NULL) {
        box_remove(b);
        return;
    }
    memset(blob, 'd', 2000);
    CHECK_INT(vfs_write_file(b->root, "/home/big", blob, 2000), FS_ENOSPC);
    CHECK_INT(vfs_write_file(b->root, "/home/big", blob, 500), 0);
    CHECK_INT(ramfs_used(b->upper), 500);
    CHECK_INT(vfs_write_file(b->root, "/home/more", blob, 600), FS_ENOSPC);
    CHECK_INT(vfs_write_file(b->root, "/home/more", blob, 500), 0);
    CHECK_INT(run_and_wait(b, "writer", "tiny"), 0);
    CHECK(b->init_code != 0 || log_has(b, "wrote 4 bytes"));
    kfree(blob);
    CHECK_INT(box_remove(b), 0);
}

void test_box_stop_remove(void) {
    Box *b = new_box("base", "stop1", NULL);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(box_spawn(b, "hog", NULL, -1, NULL), 0);
    CHECK_INT(box_spawn(b, "hog", NULL, -1, NULL), 0);
    CHECK_INT(b->live, 2);
    pause_ticks(5);
    CHECK_INT(b->state, BOX_RUNNING);
    box_stop(b);
    CHECK_INT(b->live, 0);
    CHECK_INT(b->state, BOX_EXITED);
    CHECK(b->stopped);
    CHECK(b->init_done);
    CHECK_INT(b->init_code, -9);
    CHECK_INT(b->mem_pages, 0);
    CHECK_INT(box_remove(b), 0);

    Box *c = new_box("base", "stop2", NULL);
    CHECK(c != NULL);
    if (c == NULL) {
        return;
    }
    CHECK_INT(box_spawn(c, "hog", NULL, -1, NULL), 0);
    pause_ticks(3);
    CHECK_INT(box_remove(c), 0);
    CHECK(box_find("stop2") == NULL);
    CHECK_INT(box_count(), 0);
}

void test_box_exec_running(void) {
    Box *b = new_box("base", "exec1", NULL);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(box_spawn(b, "counter", NULL, -1, NULL), 0);
    int pid = 0;
    CHECK_INT(box_spawn(b, "hello", NULL, 0, &pid), 0);
    CHECK_INT(b->live, 2);
    int code = -1;
    CHECK_INT(proc_wait(pid, &code), pid);
    CHECK_INT(code, 0);
    CHECK(log_has(b, "hello from ring 3"));
    CHECK_INT(b->live, 1);
    box_stop(b);
    CHECK_INT(b->live, 0);
    CHECK(b->init_done);
    CHECK_INT(b->init_code, -9);
    CHECK_INT(box_remove(b), 0);
}

void test_box_crash(void) {
    Box *b = new_box("base", "crash", NULL);
    CHECK(b != NULL);
    if (b == NULL) {
        return;
    }
    CHECK_INT(run_and_wait(b, "crasher", NULL), 0);
    CHECK_INT(b->init_code, -11);
    CHECK(log_has(b, "about to crash\n"));
    CHECK(log_has(b, "(crasher) killed: exception 14"));
    CHECK(log_has(b, "addr=00000000"));
    CHECK_INT(b->mem_pages, 0);
    CHECK_INT(run_and_wait(b, "hello", NULL), 0);
    CHECK_INT(b->init_code, 0);
    CHECK_INT(box_remove(b), 0);
}

void test_box_commit(void) {
    Box *a = new_box("base", "cm-a", NULL);
    CHECK(a != NULL);
    if (a == NULL) {
        return;
    }
    CHECK_INT(vfs_write_file(a->root, "/etc/motd", "custom\n", 7), 0);
    CHECK_INT(vfs_mkdirs(a->root, "/data"), 0);
    CHECK_INT(vfs_write_file(a->root, "/data/x", "xx", 2), 0);
    CHECK_INT(vfs_unlink(a->root, "/etc/hostname"), 0);

    Fs *snap = NULL;
    CHECK_INT(box_snapshot(a, &snap), 0);
    CHECK(snap != NULL);
    if (snap == NULL) {
        box_remove(a);
        return;
    }
    uint32_t files = 0;
    uint32_t bytes = 0;
    CHECK_INT(registry_totals(snap, &files, &bytes), 0);
    CHECK(files > 0);
    CHECK_INT(registry_commit("snap1", "base", snap), 0);
    CHECK(registry_exists("snap1"));
    CHECK(!registry_is_builtin("snap1"));

    ImageInfo info;
    CHECK(registry_info(2, &info));
    CHECK_STR(info.name, "snap1");
    CHECK_STR(info.parent, "base");
    CHECK(!info.builtin);
    CHECK_INT(info.files, files);

    Box *b = new_box("snap1", "cm-b", NULL);
    Box *c = new_box("snap1", "cm-c", NULL);
    CHECK(b != NULL && c != NULL);
    if (b == NULL || c == NULL) {
        box_remove(a);
        return;
    }
    FsStat st;
    CHECK(file_is(b->root, "/etc/motd", "custom\n"));
    CHECK_INT(vfs_stat(b->root, "/etc/hostname", &st), FS_ENOENT);
    CHECK(file_is(b->root, "/data/x", "xx"));
    CHECK(file_is(b->root, "/greeting.txt", "hello from the base image\n"));
    CHECK_INT(run_and_wait(b, "hello", NULL), 0);
    CHECK(log_has(b, "hello from ring 3"));

    CHECK_INT(vfs_write_file(b->root, "/etc/motd", "second\n", 7), 0);
    CHECK(file_is(b->root, "/etc/motd", "second\n"));
    CHECK(file_is(c->root, "/etc/motd", "custom\n"));
    CHECK(file_is(a->root, "/etc/motd", "custom\n"));

    CHECK_INT(registry_remove("snap1"), 0);
    CHECK(!registry_exists("snap1"));
    CHECK_INT(registry_remove("snap1"), BOX_ENOIMAGE);
    CHECK_INT(run_and_wait(c, "hello", NULL), 0);
    CHECK(file_is(c->root, "/data/x", "xx"));
    CHECK_INT(registry_remove("base"), BOX_EBUILTIN);

    Fs *tmp = ramfs_create(0);
    CHECK_INT(registry_commit("base", "base", tmp), BOX_ENAME);
    CHECK_INT(registry_commit("bad name", "base", tmp), BOX_ENAME);
    fs_put(tmp);

    char nm[16];
    for (int i = 0; i < REG_MAX_COMMITTED; i++) {
        ksnprintf(nm, sizeof nm, "fill%d", i);
        CHECK_INT(registry_commit(nm, "base", ramfs_create(0)), 0);
    }
    Fs *extra = ramfs_create(0);
    CHECK_INT(registry_commit("fill-extra", "base", extra), BOX_ENOSLOT);
    fs_put(extra);
    CHECK_INT(registry_commit("fill0", "base", ramfs_create(0)), 0);
    for (int i = 0; i < REG_MAX_COMMITTED; i++) {
        ksnprintf(nm, sizeof nm, "fill%d", i);
        CHECK_INT(registry_remove(nm), 0);
    }

    CHECK_INT(box_remove(a), 0);
    CHECK_INT(box_remove(b), 0);
    CHECK_INT(box_remove(c), 0);
}

void test_box_end(void) {
    proc_reap_detached();
    CHECK_INT(box_count(), 0);
    CHECK_INT(proc_count(), 0);
    CHECK_INT(pmm_free_frames(), base_frames);
    CHECK_INT(heap_used_now(), base_heap);
}
