#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "box/box.h"
#include "box/registry.h"
#include "console.h"
#include "fs/vfs.h"
#include "shell/shell.h"
#include "test/check.h"

static char out[8192];

static int sh(const char *line) {
    console_capture_begin(out, sizeof out);
    int r = shell_exec(line);
    console_capture_end();
    return r;
}

static bool out_has(const char *needle) {
    size_t n = strlen(needle);
    size_t len = strlen(out);
    for (size_t i = 0; i + n <= len; i++) {
        if (memcmp(out + i, needle, n) == 0) {
            return true;
        }
    }
    return false;
}

static void remove_all_boxes(void) {
    for (int i = 0; i < BOX_MAX; i++) {
        Box *b = box_at(i);
        if (b != NULL) {
            box_remove(b);
        }
    }
}

void test_shell_basic(void) {
    CHECK_INT(sh("help"), SH_OK);
    CHECK(out_has("images") && out_has("commit") && out_has("halt"));
    CHECK_INT(sh("frobnicate"), SH_ERR);
    CHECK(out_has("unknown command: frobnicate"));
    CHECK_INT(sh(""), SH_OK);
    CHECK_INT(sh("   "), SH_OK);
    CHECK_INT(sh("# a comment"), SH_OK);

    CHECK_INT(sh("echo hello   world"), SH_OK);
    CHECK_STR(out, "hello world\n");
    CHECK_INT(sh("echo \"a  b\""), SH_OK);
    CHECK_STR(out, "a  b\n");
    CHECK_INT(sh("version"), SH_OK);
    CHECK_STR(out, "boxos 0.1.0\n");
    CHECK_INT(sh("free"), SH_OK);
    CHECK(out_has("memory:"));
    CHECK_INT(sh("uptime"), SH_OK);
    CHECK(out_has("up "));
    CHECK_INT(sh("programs"), SH_OK);
    CHECK(out_has("hello") && out_has("pidshow") && out_has("forker"));
    CHECK_INT(sh("images"), SH_OK);
    CHECK(out_has("IMAGE") && out_has("base") && out_has("tiny") && out_has("builtin"));
    CHECK_INT(sh("sleep 20"), SH_OK);
    CHECK_INT(sh("sleep abc"), SH_ERR);
    CHECK(out_has("usage: sleep"));
    CHECK_INT(sh("halt"), SH_HALT);
    CHECK(out_has("system halted"));

    char longline[200];
    memset(longline, 'a', sizeof longline - 1);
    longline[sizeof longline - 1] = '\0';
    CHECK_INT(sh(longline), SH_ERR);
    CHECK(out_has("line too long"));
    CHECK_INT(sh("echo 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16"), SH_ERR);
    CHECK(out_has("too many arguments"));
}

void test_shell_run(void) {
    CHECK_INT(sh("run --name s1 base hello"), SH_OK);
    CHECK(out_has("hello from ring 3"));
    CHECK(out_has("exit status 0"));
    CHECK_INT(sh("run --name s1 base hello"), SH_ERR);
    CHECK(out_has("invalid or duplicate name"));
    CHECK_INT(sh("run base echo hi there"), SH_OK);
    CHECK(out_has("hi there\n"));
    CHECK_INT(sh("run --rm --name s2 base hello"), SH_OK);
    CHECK(box_find("s2") == NULL);
    CHECK_INT(sh("run nosuchimage hello"), SH_ERR);
    CHECK(out_has("no such image"));
    CHECK_INT(sh("run --name s3 base nosuchprog"), SH_ERR);
    CHECK(out_has("cannot start nosuchprog"));
    CHECK(box_find("s3") == NULL);
    CHECK_INT(sh("run --bogus base hello"), SH_ERR);
    CHECK(out_has("unknown option"));
    CHECK_INT(sh("run --mem abc base hello"), SH_ERR);
    CHECK(out_has("bad number"));
    CHECK_INT(sh("run --mem"), SH_ERR);
    CHECK(out_has("needs a value"));
    CHECK_INT(sh("run base"), SH_ERR);
    CHECK(out_has("usage"));

    CHECK_INT(sh("ps -a"), SH_OK);
    CHECK(out_has("s1") && out_has("exited"));
    CHECK(!out_has("s2"));
    CHECK_INT(sh("ps"), SH_OK);
    CHECK(!out_has("s1"));
    CHECK_INT(sh("inspect s1"), SH_OK);
    CHECK(out_has("image:     base"));
    CHECK(out_has("command:   hello"));
    CHECK_INT(sh("logs s1"), SH_OK);
    CHECK(out_has("hello from ring 3"));
    CHECK_INT(sh("rm s1"), SH_OK);
    CHECK(out_has("removed box"));
    CHECK_INT(sh("rm s1"), SH_ERR);
    CHECK(out_has("no such container or image"));
    remove_all_boxes();
}

void test_shell_limits(void) {
    CHECK_INT(sh("run --name m1 --mem 48 base memhog"), SH_OK);
    CHECK(out_has("exit status 2"));
    CHECK_INT(sh("run --name c1 --cpu 15 base hog"), SH_OK);
    CHECK(out_has("killed: cpu quota exceeded"));
    CHECK_INT(sh("run --name p1 --pids 3 base forker"), SH_OK);
    CHECK(out_has("forker: spawned 2"));
    CHECK(out_has("exit status 2"));
    CHECK_INT(sh("inspect m1"), SH_OK);
    CHECK(out_has("limit 48 KB"));
    CHECK_INT(sh("inspect c1"), SH_OK);
    CHECK(out_has("limit 15"));
    CHECK_INT(sh("inspect p1"), SH_OK);
    CHECK(out_has("limit 3"));
    CHECK_INT(sh("inspect nosuch"), SH_ERR);
    remove_all_boxes();
}

void test_shell_detached(void) {
    CHECK_INT(sh("run -d --name d1 base counter"), SH_OK);
    CHECK(out_has("started"));
    CHECK_INT(sh("ps"), SH_OK);
    CHECK(out_has("d1") && out_has("running") && out_has("counter"));
    CHECK_INT(sh("procs d1"), SH_OK);
    CHECK(out_has("counter"));
    CHECK_INT(sh("exec d1 hello"), SH_OK);
    CHECK(out_has("hello from ring 3"));
    CHECK_INT(sh("logs d1"), SH_OK);
    CHECK(out_has("counter 1: 0"));
    CHECK_INT(sh("stop d1"), SH_OK);
    CHECK(out_has("stopped"));
    CHECK_INT(sh("ps"), SH_OK);
    CHECK(!out_has("d1"));
    CHECK_INT(sh("ps -a"), SH_OK);
    CHECK(out_has("d1") && out_has("exited"));
    CHECK_INT(sh("exec d1 hello"), SH_ERR);
    CHECK(out_has("not running"));
    CHECK_INT(sh("start d1 hello"), SH_OK);
    CHECK(out_has("hello from ring 3"));
    CHECK_INT(sh("wait d1"), SH_OK);
    CHECK(out_has("exit status"));
    CHECK_INT(sh("rm d1"), SH_OK);
    CHECK_INT(sh("rm d1"), SH_ERR);
    CHECK_INT(sh("stop nosuch"), SH_ERR);
    remove_all_boxes();
}

void test_shell_fs(void) {
    CHECK_INT(sh("run --name f1 base hello"), SH_OK);
    CHECK_INT(sh("ls f1"), SH_OK);
    CHECK_STR(out, "bin/\netc/\ngreeting.txt\nhome/\ntmp/\n");
    CHECK_INT(sh("ls f1 /etc"), SH_OK);
    CHECK_STR(out, "hostname\nmotd\nos-release\n");
    CHECK_INT(sh("cat f1 /etc/motd"), SH_OK);
    CHECK_STR(out, "welcome to boxos\n");
    CHECK_INT(sh("write f1 /home/note.txt hello box"), SH_OK);
    CHECK_STR(out, "wrote 10 bytes\n");
    CHECK_INT(sh("cat f1 /home/note.txt"), SH_OK);
    CHECK_STR(out, "hello box\n");
    CHECK_INT(sh("diff f1"), SH_OK);
    CHECK(out_has("C /home\n"));
    CHECK(out_has("A /home/note.txt\n"));

    Box *f1 = box_find("f1");
    CHECK(f1 != NULL);
    if (f1 == NULL) {
        return;
    }
    CHECK_INT(vfs_unlink(f1->root, "/etc/hostname"), 0);
    CHECK_INT(sh("diff f1"), SH_OK);
    CHECK(out_has("D /etc/hostname\n"));
    CHECK(out_has("C /etc\n"));
    CHECK_INT(sh("ls f1 /etc"), SH_OK);
    CHECK_STR(out, "motd\nos-release\n");

    CHECK_INT(sh("commit f1 snapA"), SH_OK);
    CHECK(out_has("committed snapA ("));
    CHECK_INT(sh("images"), SH_OK);
    CHECK(out_has("snapA") && out_has("committed"));
    CHECK_INT(sh("run --name f2 snapA hello"), SH_OK);
    CHECK(out_has("hello from ring 3"));
    CHECK_INT(sh("cat f2 /home/note.txt"), SH_OK);
    CHECK_STR(out, "hello box\n");
    CHECK_INT(sh("ls f2 /etc"), SH_OK);
    CHECK_STR(out, "motd\nos-release\n");

    CHECK_INT(sh("ls nosuch"), SH_ERR);
    CHECK(out_has("no such container"));
    CHECK_INT(sh("cat f1 /nonexistent"), SH_ERR);
    CHECK(out_has("no such file"));
    CHECK_INT(sh("ls f1 /etc/motd"), SH_ERR);
    CHECK(out_has("not a directory"));
    CHECK_INT(sh("write f1 /nodir/x text"), SH_ERR);
    CHECK(out_has("no such file"));
    CHECK_INT(sh("commit f1 base"), SH_ERR);
    CHECK(out_has("invalid or duplicate name"));
    CHECK_INT(sh("commit f1"), SH_ERR);
    CHECK(out_has("usage"));

    CHECK_INT(sh("rm snapA"), SH_OK);
    CHECK(out_has("removed image snapA"));
    CHECK_INT(sh("rm base"), SH_ERR);
    CHECK(out_has("built-in"));
    remove_all_boxes();
}
