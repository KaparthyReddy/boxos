#include "box/box.h"

#include <stdarg.h>

#include "arch/irq.h"
#include "arch/pit.h"
#include "box/registry.h"
#include "fs/overlay.h"
#include "fs/ramfs.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "panic.h"
#include "proc/process.h"

static Box boxes[BOX_MAX];
static int next_box_id = 1;
static Fs *host_root;

const char *box_strerror(int err) {
    switch (err) {
    case BOX_ENOIMAGE:
        return "no such image";
    case BOX_ENOSLOT:
        return "too many containers or images";
    case BOX_ENAME:
        return "invalid or duplicate name";
    case BOX_ENORUN:
        return "no such container";
    case BOX_ENOMEM:
        return "out of memory";
    case BOX_EBUSY:
        return "resource busy";
    case BOX_ELIMIT:
        return "process limit reached";
    case BOX_ESPAWN:
        return "cannot start process";
    case BOX_EBUILTIN:
        return "built-in image";
    case -1:
        return "cannot start process";
    default:
        return fs_strerror(err);
    }
}

void box_init(void) {
    memset(boxes, 0, sizeof boxes);
    next_box_id = 1;
    Fs *img = NULL;
    if (registry_open("base", &img) != 0) {
        kpanic("box: the base image is missing");
    }
    Fs *upper = ramfs_create(0);
    Fs *lowers[1] = {img};
    host_root = upper != NULL ? overlay_create(upper, lowers, 1) : NULL;
    fs_put(upper);
    fs_put(img);
    if (host_root == NULL) {
        kpanic("box: cannot create the host root filesystem");
    }
}

Fs *box_host_root(void) {
    return host_root;
}

Box *box_get(int id) {
    if (id <= 0) {
        return NULL;
    }
    for (int i = 0; i < BOX_MAX; i++) {
        if (boxes[i].state != BOX_FREE && boxes[i].id == id) {
            return &boxes[i];
        }
    }
    return NULL;
}

Fs *box_fs_for(const Process *p) {
    if (p->box != 0) {
        Box *b = box_get(p->box);
        if (b != NULL && b->root != NULL) {
            return b->root;
        }
    }
    return host_root;
}

Box *box_at(int index) {
    if (index < 0 || index >= BOX_MAX || boxes[index].state == BOX_FREE) {
        return NULL;
    }
    return &boxes[index];
}

int box_count(void) {
    int n = 0;
    for (int i = 0; i < BOX_MAX; i++) {
        if (boxes[i].state != BOX_FREE) {
            n++;
        }
    }
    return n;
}

static bool all_digits(const char *s) {
    if (s[0] == '\0') {
        return false;
    }
    for (; *s != '\0'; s++) {
        if (*s < '0' || *s > '9') {
            return false;
        }
    }
    return true;
}

Box *box_find(const char *ref) {
    if (all_digits(ref)) {
        int id = 0;
        for (const char *p = ref; *p != '\0' && id < 100000; p++) {
            id = id * 10 + (*p - '0');
        }
        return box_get(id);
    }
    for (int i = 0; i < BOX_MAX; i++) {
        if (boxes[i].state != BOX_FREE && strcmp(boxes[i].name, ref) == 0) {
            return &boxes[i];
        }
    }
    return NULL;
}

Box *box_create(const char *image, const char *name, const BoxLimits *limits, int *err) {
    int dummy = 0;
    if (err == NULL) {
        err = &dummy;
    }
    *err = 0;
    if (name != NULL && name[0] != '\0') {
        if (!registry_name_ok(name) || all_digits(name) || box_find(name) != NULL) {
            *err = BOX_ENAME;
            return NULL;
        }
    }
    Box *b = NULL;
    for (int i = 0; i < BOX_MAX; i++) {
        if (boxes[i].state == BOX_FREE) {
            b = &boxes[i];
            break;
        }
    }
    if (b == NULL) {
        *err = BOX_ENOSLOT;
        return NULL;
    }
    Fs *img = NULL;
    int r = registry_open(image, &img);
    if (r != 0) {
        *err = BOX_ENOIMAGE;
        return NULL;
    }
    uint32_t disk_bytes = limits != NULL ? limits->disk_kb * 1024u : 0;
    Fs *upper = ramfs_create(disk_bytes);
    Fs *lowers[1] = {img};
    Fs *root = upper != NULL ? overlay_create(upper, lowers, 1) : NULL;
    fs_put(img);
    char *log = kmalloc(BOX_LOG_MAX);
    if (upper == NULL || root == NULL || log == NULL) {
        fs_put(root);
        fs_put(upper);
        kfree(log);
        *err = BOX_ENOMEM;
        return NULL;
    }
    memset(b, 0, sizeof *b);
    b->id = next_box_id++;
    b->state = BOX_RUNNING;
    if (name != NULL && name[0] != '\0') {
        strncpy(b->name, name, BOX_NAME_MAX - 1);
    } else {
        ksnprintf(b->name, sizeof b->name, "box%d", b->id);
    }
    strncpy(b->image, image, BOX_NAME_MAX - 1);
    b->root = root;
    b->upper = upper;
    if (limits != NULL) {
        b->limits = *limits;
    }
    b->next_vpid = 1;
    b->created_tick = pit_ticks();
    b->log = log;
    b->log[0] = '\0';
    return b;
}

int box_spawn(Box *b, const char *prog, const char *args, int parent, int *pid_out) {
    if (b == NULL || b->state == BOX_FREE) {
        return BOX_ENORUN;
    }
    char path[FS_PATH_MAX];
    if (prog[0] == '/') {
        ksnprintf(path, sizeof path, "%s", prog);
    } else {
        ksnprintf(path, sizeof path, "/bin/%s", prog);
    }
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    if (r != 0) {
        return r;
    }
    int pid = proc_spawn_path(b->root, norm, args, parent, b->id);
    if (pid < 0) {
        return pid;
    }
    if (b->command[0] == '\0') {
        const char *base = norm;
        for (const char *q = norm; *q != '\0'; q++) {
            if (*q == '/') {
                base = q + 1;
            }
        }
        strncpy(b->command, base, PROC_NAME_MAX - 1);
    }
    if (pid_out != NULL) {
        *pid_out = pid;
    }
    return 0;
}

void box_stop(Box *b) {
    b->stopped = true;
    uint32_t flags = irq_save();
    for (int i = 1; i < MAX_PROCS; i++) {
        Process *p = &procs[i];
        if (p->state != P_UNUSED && p->state != P_ZOMBIE && p->box == b->id) {
            proc_kill(p, -9);
        }
    }
    irq_restore(flags);
}

int box_remove(Box *b) {
    box_stop(b);
    proc_reap_box(b->id);
    for (int i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != P_UNUSED && procs[i].box == b->id) {
            return BOX_EBUSY;
        }
    }
    fs_put(b->root);
    fs_put(b->upper);
    kfree(b->log);
    memset(b, 0, sizeof *b);
    return 0;
}

bool box_wait_exit(Box *b, uint32_t timeout_ticks) {
    uint32_t start = pit_ticks();
    while (b->live > 0) {
        if (timeout_ticks != 0 && pit_ticks() - start >= timeout_ticks) {
            return false;
        }
        proc_reap_detached();
        sched_idle_hlt();
    }
    return true;
}

static int copy_tree(Fs *src, Fs *dst, const char *path, int depth) {
    if (depth > 16) {
        return FS_ENAMETOOLONG;
    }
    for (uint32_t i = 0;; i++) {
        char name[FS_NAME_MAX + 1];
        uint32_t type = 0;
        int r = vfs_readdir(src, path, i, name, sizeof name, &type);
        if (r < 0) {
            return r;
        }
        if (r == 0) {
            return 0;
        }
        char child[FS_PATH_MAX];
        r = fs_join(path, name, child, sizeof child);
        if (r != 0) {
            return r;
        }
        if (type == FS_DIR) {
            r = vfs_mkdir(dst, child);
            if (r != 0) {
                return r;
            }
            r = copy_tree(src, dst, child, depth + 1);
            if (r != 0) {
                return r;
            }
        } else {
            uint8_t *data = NULL;
            uint32_t size = 0;
            r = vfs_read_all(src, child, &data, &size);
            if (r != 0) {
                return r;
            }
            r = vfs_write_file(dst, child, data, size);
            kfree(data);
            if (r != 0) {
                return r;
            }
        }
    }
}

int box_snapshot(Box *b, Fs **out) {
    Fs *snap = ramfs_create(0);
    if (snap == NULL) {
        return BOX_ENOMEM;
    }
    int r = copy_tree(b->root, snap, "/", 0);
    if (r != 0) {
        fs_put(snap);
        return r;
    }
    *out = snap;
    return 0;
}

uint32_t box_mem_kb(const Box *b) {
    return b->mem_pages * (PAGE_SIZE / 1024u);
}

void box_log_write(Box *b, const char *s, size_t n) {
    if (b->log == NULL || n == 0) {
        return;
    }
    size_t room = BOX_LOG_MAX - 1 - b->log_len;
    if (n > room) {
        n = room;
        b->log_truncated = true;
    }
    memcpy(b->log + b->log_len, s, n);
    b->log_len += (uint32_t)n;
    b->log[b->log_len] = '\0';
}

void box_logf(Box *b, const char *fmt, ...) {
    char tmp[200];
    va_list ap;
    va_start(ap, fmt);
    int n = kvsnprintf(tmp, sizeof tmp, fmt, ap);
    va_end(ap);
    if (n > (int)sizeof tmp - 1) {
        n = (int)sizeof tmp - 1;
    }
    if (n > 0) {
        box_log_write(b, tmp, (size_t)n);
    }
}

bool box_charge_page(int id) {
    Box *b = box_get(id);
    if (b == NULL) {
        return false;
    }
    if (b->limits.mem_kb != 0) {
        uint32_t limit_pages = (b->limits.mem_kb + 3u) / 4u;
        if (b->mem_pages >= limit_pages) {
            return false;
        }
    }
    b->mem_pages++;
    return true;
}

void box_uncharge_pages(int id, uint32_t n) {
    Box *b = box_get(id);
    if (b == NULL) {
        return;
    }
    b->mem_pages = b->mem_pages > n ? b->mem_pages - n : 0;
}

int box_check_spawn(int id) {
    Box *b = box_get(id);
    if (b == NULL) {
        return BOX_ENORUN;
    }
    if (b->limits.pids != 0 && b->live >= b->limits.pids) {
        return BOX_ELIMIT;
    }
    return 0;
}

int box_next_vpid(int id) {
    Box *b = box_get(id);
    return b != NULL ? b->next_vpid++ : 0;
}

void box_on_spawn(int id, int pid) {
    Box *b = box_get(id);
    if (b == NULL) {
        return;
    }
    if (b->live == 0) {
        b->init_pid = pid;
        b->init_done = false;
        b->init_code = 0;
        b->cpu_killed = false;
        b->stopped = false;
    }
    b->live++;
    b->state = BOX_RUNNING;
}

void box_on_exit(int id, int pid, int code) {
    Box *b = box_get(id);
    if (b == NULL) {
        return;
    }
    if (b->live > 0) {
        b->live--;
    }
    if (pid == b->init_pid) {
        b->init_done = true;
        b->init_code = code;
    }
    if (b->live == 0) {
        b->state = BOX_EXITED;
    }
}

void box_account_tick(int id) {
    Box *b = box_get(id);
    if (b != NULL) {
        b->cpu_ticks++;
    }
}

bool box_cpu_exceeded(int id) {
    Box *b = box_get(id);
    return b != NULL && b->limits.cpu_ticks != 0 && b->cpu_ticks >= b->limits.cpu_ticks;
}

void box_note_cpu_kill(int id) {
    Box *b = box_get(id);
    if (b != NULL && !b->cpu_killed) {
        b->cpu_killed = true;
        box_logf(b, "[kernel] cpu quota exceeded\n");
    }
}
