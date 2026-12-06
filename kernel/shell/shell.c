#include "shell/shell.h"

#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/io.h"
#include "arch/pit.h"
#include "box/box.h"
#include "box/errors.h"
#include "box/registry.h"
#include "console.h"
#include "fs/overlay.h"
#include "fs/vfs.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "proc/process.h"
#include "proc/progs.h"
#include "qemu.h"

#define SHELL_LINE_MAX 128
#define SHELL_ARGV_MAX 16
#define LS_MAX 64
#define QUEUE_SIZE 256

static int queue[QUEUE_SIZE];
static int q_head;
static int q_tail;

static void queue_push(int c) {
    int next = (q_head + 1) % QUEUE_SIZE;
    if (next != q_tail) {
        queue[q_head] = c;
        q_head = next;
    }
}

static int shell_getc(void) {
    if (q_head != q_tail) {
        int c = queue[q_tail];
        q_tail = (q_tail + 1) % QUEUE_SIZE;
        return c;
    }
    return console_try_getc();
}

static bool poll_interrupt(void) {
    for (int i = 0; i < 64; i++) {
        int c = console_try_getc();
        if (c < 0) {
            break;
        }
        if (c == 3) {
            return true;
        }
        queue_push(c);
    }
    return false;
}

static int sh_error(const char *fmt, ...) {
    va_list ap;
    kprintf("error: ");
    va_start(ap, fmt);
    kvprintf(fmt, ap);
    va_end(ap);
    kprintf("\n");
    return SH_ERR;
}

static bool parse_uint(const char *s, uint32_t *out) {
    if (s[0] == '\0') {
        return false;
    }
    uint32_t v = 0;
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9' || v > 400000000u) {
            return false;
        }
        v = v * 10u + (uint32_t)(*s - '0');
    }
    *out = v;
    return true;
}

static void join_args(int argc, char **argv, int from, char *out, size_t cap) {
    size_t pos = 0;
    out[0] = '\0';
    for (int i = from; i < argc; i++) {
        size_t n = strlen(argv[i]);
        if (pos + (pos != 0 ? 1u : 0u) + n + 1 > cap) {
            break;
        }
        if (pos != 0) {
            out[pos++] = ' ';
        }
        memcpy(out + pos, argv[i], n);
        pos += n;
        out[pos] = '\0';
    }
}

static Box *need_box(const char *ref, const char *cmd) {
    Box *b = box_find(ref);
    if (b == NULL) {
        sh_error("%s: no such container: %s", cmd, ref);
    }
    return b;
}

static void print_log(const Box *b, uint32_t from) {
    if (b->log == NULL || from >= b->log_len) {
        return;
    }
    for (uint32_t i = from; i < b->log_len; i++) {
        console_putc(b->log[i]);
    }
    if (b->log[b->log_len - 1] != '\n') {
        console_putc('\n');
    }
    if (b->log_truncated) {
        kprintf("[log truncated]\n");
    }
}

static void print_status(const Box *b) {
    if (b->cpu_killed) {
        kprintf("[box %d] killed: cpu quota exceeded\n", b->id);
    } else {
        kprintf("[box %d] exit status %d\n", b->id, b->init_code);
    }
}

static bool wait_for_box(Box *b) {
    while (b->live > 0) {
        if (poll_interrupt()) {
            kprintf("^C\n");
            box_stop(b);
            return false;
        }
        proc_reap_detached();
        sched_idle_hlt();
    }
    return true;
}

static int cmd_help(int argc, char **argv);

static int cmd_echo(int argc, char **argv) {
    (void)argc;
    char text[SHELL_LINE_MAX];
    join_args(argc, argv, 1, text, sizeof text);
    kprintf("%s\n", text);
    return SH_OK;
}

static int cmd_version(int argc, char **argv) {
    (void)argc;
    (void)argv;
    kprintf("boxos 0.1.0\n");
    return SH_OK;
}

static int cmd_free(int argc, char **argv) {
    (void)argc;
    (void)argv;
    HeapStats hs;
    heap_stats(&hs);
    kprintf("memory: %u KB free of %u KB, heap %u KB used of %u KB\n", pmm_free_frames() * 4u,
            pmm_usable_frames() * 4u, hs.used / 1024u, hs.total / 1024u);
    return SH_OK;
}

static int cmd_uptime(int argc, char **argv) {
    (void)argc;
    (void)argv;
    uint32_t t = pit_ticks();
    uint32_t hz = pit_frequency();
    kprintf("up %u.%02u s (%u ticks)\n", t / hz, (t % hz) * 100u / hz, t);
    return SH_OK;
}

static int cmd_programs(int argc, char **argv) {
    (void)argc;
    (void)argv;
    for (size_t i = 0; i < prog_count(); i++) {
        const Program *p = prog_at(i);
        kprintf("%-10s %u bytes\n", p->name, (uint32_t)(p->end - p->start));
    }
    return SH_OK;
}

static int cmd_halt(int argc, char **argv) {
    (void)argc;
    (void)argv;
    kprintf("system halted\n");
    return SH_HALT;
}

static int cmd_sleep(int argc, char **argv) {
    uint32_t ms = 0;
    if (argc != 2 || !parse_uint(argv[1], &ms)) {
        return sh_error("usage: sleep <milliseconds>");
    }
    uint32_t ticks = ms * pit_frequency() / 1000u;
    uint32_t start = pit_ticks();
    while (pit_ticks() - start < ticks) {
        if (poll_interrupt()) {
            kprintf("^C\n");
            break;
        }
        proc_reap_detached();
        sched_idle_hlt();
    }
    return SH_OK;
}

static int cmd_images(int argc, char **argv) {
    (void)argc;
    (void)argv;
    kprintf("%-14s %-10s %6s %9s\n", "IMAGE", "TYPE", "FILES", "BYTES");
    ImageInfo info;
    for (int i = 0; registry_info(i, &info); i++) {
        kprintf("%-14s %-10s %6u %9u\n", info.name, info.builtin ? "builtin" : "committed",
                info.files, info.bytes);
    }
    return SH_OK;
}

static const char *state_text(const Box *b) {
    if (b->state == BOX_EXITED) {
        return "exited";
    }
    return b->live > 0 ? "running" : "created";
}

static int cmd_ps(int argc, char **argv) {
    bool all = argc > 1 && strcmp(argv[1], "-a") == 0;
    kprintf("%-3s %-13s %-13s %-8s %5s %8s %6s  %s\n", "ID", "NAME", "IMAGE", "STATE", "PROCS",
            "MEM(KB)", "CPU", "COMMAND");
    for (int i = 0; i < BOX_MAX; i++) {
        Box *b = box_at(i);
        if (b == NULL || (!all && b->live == 0)) {
            continue;
        }
        kprintf("%-3d %-13s %-13s %-8s %5u %8u %6u  %s\n", b->id, b->name, b->image,
                state_text(b), b->live, box_mem_kb(b), b->cpu_ticks, b->command);
    }
    return SH_OK;
}

static int cmd_procs(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: procs <box>");
    }
    Box *b = need_box(argv[1], "procs");
    if (b == NULL) {
        return SH_ERR;
    }
    kprintf("%-5s %-8s %-9s %s\n", "PID", "HOSTPID", "STATE", "NAME");
    for (int i = 1; i < MAX_PROCS; i++) {
        Process *p = &procs[i];
        if (p->state == P_UNUSED || p->box != b->id) {
            continue;
        }
        kprintf("%-5d %-8d %-9s %s\n", p->vpid, p->pid, pstate_name(p->state), p->name);
    }
    return SH_OK;
}

static int cmd_run(int argc, char **argv) {
    bool detach = false;
    bool remove_after = false;
    const char *name = NULL;
    BoxLimits lim;
    memset(&lim, 0, sizeof lim);
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        const char *opt = argv[i];
        if (strcmp(opt, "-d") == 0 || strcmp(opt, "--detach") == 0) {
            detach = true;
            continue;
        }
        if (strcmp(opt, "--rm") == 0) {
            remove_after = true;
            continue;
        }
        uint32_t *target = NULL;
        bool is_name = false;
        if (strcmp(opt, "--name") == 0) {
            is_name = true;
        } else if (strcmp(opt, "--mem") == 0) {
            target = &lim.mem_kb;
        } else if (strcmp(opt, "--pids") == 0) {
            target = &lim.pids;
        } else if (strcmp(opt, "--cpu") == 0) {
            target = &lim.cpu_ticks;
        } else if (strcmp(opt, "--disk") == 0) {
            target = &lim.disk_kb;
        } else {
            return sh_error("run: unknown option %s", opt);
        }
        if (i + 1 >= argc) {
            return sh_error("run: %s needs a value", opt);
        }
        const char *value = argv[++i];
        if (is_name) {
            name = value;
        } else if (!parse_uint(value, target)) {
            return sh_error("run: bad number '%s'", value);
        }
    }
    if (argc - i < 2) {
        return sh_error("usage: run [options] <image> <program> [args...]");
    }
    const char *image = argv[i++];
    const char *prog = argv[i++];
    char args[PROC_ARGS_MAX];
    join_args(argc, argv, i, args, sizeof args);

    int err = 0;
    Box *b = box_create(image, name, &lim, &err);
    if (b == NULL) {
        return sh_error("run: %s: %s", name != NULL && err == BOX_ENAME ? name : image,
                        box_strerror(err));
    }
    int pid = 0;
    int r = box_spawn(b, prog, args, -1, &pid);
    if (r != 0) {
        box_remove(b);
        return sh_error("run: cannot start %s: %s", prog, box_strerror(r));
    }
    if (detach) {
        kprintf("box %d started\n", b->id);
        return SH_OK;
    }
    wait_for_box(b);
    print_log(b, 0);
    print_status(b);
    if (remove_after) {
        box_remove(b);
    }
    return SH_OK;
}

static int run_in_box(int argc, char **argv, bool need_running, const char *cmd) {
    if (argc < 3) {
        return sh_error("usage: %s <box> <program> [args...]", cmd);
    }
    Box *b = need_box(argv[1], cmd);
    if (b == NULL) {
        return SH_ERR;
    }
    if (need_running && b->live == 0) {
        return sh_error("%s: container %d is not running (use 'start')", cmd, b->id);
    }
    char args[PROC_ARGS_MAX];
    join_args(argc, argv, 3, args, sizeof args);
    uint32_t before = b->log_len;
    int pid = 0;
    int r = box_spawn(b, argv[2], args, 0, &pid);
    if (r != 0) {
        return sh_error("%s: cannot start %s: %s", cmd, argv[2], box_strerror(r));
    }
    int code = 0;
    proc_wait(pid, &code);
    print_log(b, before);
    if (code != 0) {
        kprintf("[box %d] exit status %d\n", b->id, code);
    }
    return SH_OK;
}

static int cmd_exec(int argc, char **argv) {
    return run_in_box(argc, argv, true, "exec");
}

static int cmd_start(int argc, char **argv) {
    return run_in_box(argc, argv, false, "start");
}

static int cmd_logs(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: logs <box>");
    }
    Box *b = need_box(argv[1], "logs");
    if (b == NULL) {
        return SH_ERR;
    }
    print_log(b, 0);
    return SH_OK;
}

static int cmd_stop(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: stop <box>");
    }
    Box *b = need_box(argv[1], "stop");
    if (b == NULL) {
        return SH_ERR;
    }
    box_stop(b);
    kprintf("box %d stopped\n", b->id);
    return SH_OK;
}

static int cmd_wait(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: wait <box>");
    }
    Box *b = need_box(argv[1], "wait");
    if (b == NULL) {
        return SH_ERR;
    }
    wait_for_box(b);
    print_status(b);
    return SH_OK;
}

static int cmd_rm(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: rm <box|image>");
    }
    Box *b = box_find(argv[1]);
    if (b != NULL) {
        int id = b->id;
        int r = box_remove(b);
        if (r != 0) {
            return sh_error("rm: %s", box_strerror(r));
        }
        kprintf("removed box %d\n", id);
        return SH_OK;
    }
    if (registry_exists(argv[1])) {
        int r = registry_remove(argv[1]);
        if (r == BOX_EBUILTIN) {
            return sh_error("rm: %s is a built-in image", argv[1]);
        }
        if (r != 0) {
            return sh_error("rm: %s", box_strerror(r));
        }
        kprintf("removed image %s\n", argv[1]);
        return SH_OK;
    }
    return sh_error("rm: no such container or image: %s", argv[1]);
}

static int cmd_commit(int argc, char **argv) {
    if (argc != 3) {
        return sh_error("usage: commit <box> <image>");
    }
    Box *b = need_box(argv[1], "commit");
    if (b == NULL) {
        return SH_ERR;
    }
    Fs *snap = NULL;
    int r = box_snapshot(b, &snap);
    if (r != 0) {
        return sh_error("commit: %s", box_strerror(r));
    }
    uint32_t files = 0;
    uint32_t bytes = 0;
    registry_totals(snap, &files, &bytes);
    r = registry_commit(argv[2], b->image, snap);
    if (r != 0) {
        fs_put(snap);
        return sh_error("commit: %s: %s", argv[2], box_strerror(r));
    }
    kprintf("committed %s (%u files, %u bytes)\n", argv[2], files, bytes);
    return SH_OK;
}

static void diff_dir(Box *b, const char *path, int depth) {
    Fs *image = overlay_layer(b->root, 1);
    for (uint32_t i = 0;; i++) {
        char name[FS_NAME_MAX + 1];
        uint32_t type = 0;
        int r = vfs_readdir(b->upper, path, i, name, sizeof name, &type);
        if (r <= 0) {
            break;
        }
        if (strcmp(name, ".wh..opq") == 0) {
            continue;
        }
        char child[FS_PATH_MAX];
        if (strncmp(name, ".wh.", 4) == 0) {
            if (fs_join(path, name + 4, child, sizeof child) == 0) {
                kprintf("D %s\n", child);
            }
            continue;
        }
        if (fs_join(path, name, child, sizeof child) != 0) {
            continue;
        }
        FsStat st;
        bool in_image = image != NULL && vfs_stat(image, child, &st) == 0;
        kprintf("%c %s\n", in_image ? 'C' : 'A', child);
        if (type == FS_DIR && depth < 12) {
            diff_dir(b, child, depth + 1);
        }
    }
}

static int cmd_diff(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: diff <box>");
    }
    Box *b = need_box(argv[1], "diff");
    if (b == NULL) {
        return SH_ERR;
    }
    diff_dir(b, "/", 0);
    return SH_OK;
}

static int cmd_ls(int argc, char **argv) {
    if (argc < 2 || argc > 3) {
        return sh_error("usage: ls <box> [path]");
    }
    Box *b = need_box(argv[1], "ls");
    if (b == NULL) {
        return SH_ERR;
    }
    const char *path = argc > 2 ? argv[2] : "/";
    static char names[LS_MAX][FS_NAME_MAX + 2];
    int count = 0;
    for (uint32_t i = 0;; i++) {
        char nm[FS_NAME_MAX + 1];
        uint32_t ty = 0;
        int r = vfs_readdir(b->root, path, i, nm, sizeof nm, &ty);
        if (r < 0) {
            return sh_error("ls: %s: %s", path, fs_strerror(r));
        }
        if (r == 0 || count >= LS_MAX) {
            break;
        }
        ksnprintf(names[count], sizeof names[count], "%s%s", nm, ty == FS_DIR ? "/" : "");
        count++;
    }
    for (int i = 1; i < count; i++) {
        char tmp[FS_NAME_MAX + 2];
        memcpy(tmp, names[i], sizeof tmp);
        int j = i - 1;
        while (j >= 0 && strcmp(names[j], tmp) > 0) {
            memcpy(names[j + 1], names[j], sizeof names[j]);
            j--;
        }
        memcpy(names[j + 1], tmp, sizeof tmp);
    }
    for (int i = 0; i < count; i++) {
        kprintf("%s\n", names[i]);
    }
    return SH_OK;
}

static int cmd_cat(int argc, char **argv) {
    if (argc != 3) {
        return sh_error("usage: cat <box> <path>");
    }
    Box *b = need_box(argv[1], "cat");
    if (b == NULL) {
        return SH_ERR;
    }
    uint8_t *data = NULL;
    uint32_t size = 0;
    int r = vfs_read_all(b->root, argv[2], &data, &size);
    if (r != 0) {
        return sh_error("cat: %s: %s", argv[2], fs_strerror(r));
    }
    for (uint32_t i = 0; i < size; i++) {
        console_putc((char)data[i]);
    }
    if (size > 0 && data[size - 1] != '\n') {
        console_putc('\n');
    }
    kfree(data);
    return SH_OK;
}

static int cmd_write(int argc, char **argv) {
    if (argc < 4) {
        return sh_error("usage: write <box> <path> <text...>");
    }
    Box *b = need_box(argv[1], "write");
    if (b == NULL) {
        return SH_ERR;
    }
    char text[SHELL_LINE_MAX];
    join_args(argc, argv, 3, text, sizeof text - 1);
    uint32_t len = (uint32_t)strlen(text);
    text[len++] = '\n';
    int r = vfs_write_file(b->root, argv[2], text, len);
    if (r != 0) {
        return sh_error("write: %s: %s", argv[2], fs_strerror(r));
    }
    kprintf("wrote %u bytes\n", len);
    return SH_OK;
}

static int cmd_inspect(int argc, char **argv) {
    if (argc != 2) {
        return sh_error("usage: inspect <box>");
    }
    Box *b = need_box(argv[1], "inspect");
    if (b == NULL) {
        return SH_ERR;
    }
    kprintf("id:        %d\n", b->id);
    kprintf("name:      %s\n", b->name);
    kprintf("image:     %s\n", b->image);
    kprintf("state:     %s\n", state_text(b));
    kprintf("command:   %s\n", b->command);
    kprintf("processes: %u\n", b->live);
    kprintf("memory:    %u KB used, limit %u KB\n", box_mem_kb(b), b->limits.mem_kb);
    kprintf("cpu:       %u ticks used, limit %u\n", b->cpu_ticks, b->limits.cpu_ticks);
    kprintf("pids:      limit %u\n", b->limits.pids);
    kprintf("disk:      limit %u KB\n", b->limits.disk_kb);
    kprintf("exit code: %d\n", b->init_code);
    return SH_OK;
}

typedef struct {
    const char *name;
    int (*fn)(int argc, char **argv);
    const char *help;
} Command;

static const Command commands[] = {
    {"help", cmd_help, "list commands"},
    {"images", cmd_images, "list images"},
    {"run", cmd_run, "run [-d] [--rm] [--name N] [--mem KB] [--pids N] [--cpu TICKS] [--disk KB] <image> <prog> [args]"},
    {"ps", cmd_ps, "ps [-a]: list containers"},
    {"procs", cmd_procs, "procs <box>: processes inside a container (pid namespace)"},
    {"exec", cmd_exec, "exec <box> <prog> [args]: run a program in a running container"},
    {"start", cmd_start, "start <box> <prog> [args]: run a program in an existing container"},
    {"logs", cmd_logs, "logs <box>: show container output"},
    {"stop", cmd_stop, "stop <box>: kill a container's processes"},
    {"wait", cmd_wait, "wait <box>: wait for a container to exit"},
    {"rm", cmd_rm, "rm <box|image>: remove a container or committed image"},
    {"commit", cmd_commit, "commit <box> <image>: save a container as a new image"},
    {"diff", cmd_diff, "diff <box>: files added (A), changed (C) or deleted (D)"},
    {"ls", cmd_ls, "ls <box> [path]: list a directory inside a container"},
    {"cat", cmd_cat, "cat <box> <path>: print a file inside a container"},
    {"write", cmd_write, "write <box> <path> <text...>: write a file inside a container"},
    {"inspect", cmd_inspect, "inspect <box>: details and limits"},
    {"sleep", cmd_sleep, "sleep <ms>"},
    {"echo", cmd_echo, "echo <text...>"},
    {"free", cmd_free, "memory usage"},
    {"uptime", cmd_uptime, "time since boot"},
    {"programs", cmd_programs, "list built-in programs"},
    {"version", cmd_version, "kernel version"},
    {"halt", cmd_halt, "power off"},
};

static int cmd_help(int argc, char **argv) {
    (void)argc;
    (void)argv;
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        kprintf("%-9s %s\n", commands[i].name, commands[i].help);
    }
    return SH_OK;
}

static int tokenize(char *line, char **argv, int max) {
    int argc = 0;
    char *p = line;
    while (*p != '\0') {
        while (*p == ' ' || *p == '\t') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        if (argc >= max) {
            return -1;
        }
        if (*p == '"') {
            p++;
            argv[argc++] = p;
            while (*p != '\0' && *p != '"') {
                p++;
            }
            if (*p == '"') {
                *p++ = '\0';
            }
        } else {
            argv[argc++] = p;
            while (*p != '\0' && *p != ' ' && *p != '\t') {
                p++;
            }
            if (*p != '\0') {
                *p++ = '\0';
            }
        }
    }
    return argc;
}

int shell_exec(const char *line) {
    char buf[SHELL_LINE_MAX];
    size_t n = strlen(line);
    if (n >= sizeof buf) {
        return sh_error("line too long");
    }
    memcpy(buf, line, n + 1);
    char *argv[SHELL_ARGV_MAX];
    int argc = tokenize(buf, argv, SHELL_ARGV_MAX);
    if (argc < 0) {
        return sh_error("too many arguments");
    }
    if (argc == 0 || argv[0][0] == '#') {
        return SH_OK;
    }
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        if (strcmp(argv[0], commands[i].name) == 0) {
            return commands[i].fn(argc, argv);
        }
    }
    kprintf("unknown command: %s (try 'help')\n", argv[0]);
    return SH_ERR;
}

static int read_line(char *buf, size_t cap) {
    size_t len = 0;
    for (;;) {
        int c = shell_getc();
        if (c < 0) {
            proc_reap_detached();
            sched_idle_hlt();
            continue;
        }
        if (c == '\n') {
            console_putc('\n');
            buf[len] = '\0';
            return (int)len;
        }
        if (c == 3) {
            kprintf("^C\n");
            buf[0] = '\0';
            return 0;
        }
        if (c == '\b') {
            if (len > 0) {
                len--;
                kprintf("\b \b");
            }
            continue;
        }
        if (c >= 32 && c < 127 && len + 1 < cap) {
            buf[len++] = (char)c;
            console_putc((char)c);
        }
    }
}

void shell_run(void) {
    char line[SHELL_LINE_MAX];
    kprintf("type 'help' for commands, 'halt' to power off\n");
    for (;;) {
        kprintf("boxos> ");
        read_line(line, sizeof line);
        if (shell_exec(line) == SH_HALT) {
            qemu_exit(QEMU_EXIT_OK);
            cpu_halt_forever();
        }
    }
}
