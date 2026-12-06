#include "proc/syscall.h"

#include "arch/isr.h"
#include "arch/pit.h"
#include "box/box.h"
#include "console.h"
#include "fs/vfs.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "mm/vmm.h"
#include "proc/process.h"
#include "proc/progs.h"
#include "proc/sysnums.h"

#define WRITE_MAX 4096u
#define FS_IO_MAX 4096u

static int copy_user_cstr(Process *p, uint32_t uptr, char *out, int max) {
    for (int i = 0; i < max - 1; i++) {
        char ch;
        if (!vmm_copy_from(p->pd, &ch, uptr + (uint32_t)i, 1)) {
            return -1;
        }
        out[i] = ch;
        if (ch == '\0') {
            return i;
        }
    }
    return -1;
}

static int do_write(Process *p, int fd, uint32_t uptr, uint32_t len) {
    if (fd != 1 && fd != 2) {
        return -1;
    }
    if (len > WRITE_MAX) {
        len = WRITE_MAX;
    }
    if (!vmm_user_range_ok(p->pd, uptr, len, false)) {
        return -1;
    }
    Box *b = p->box != 0 ? box_get(p->box) : NULL;
    char chunk[128];
    uint32_t done = 0;
    while (done < len) {
        uint32_t n = len - done;
        if (n > sizeof chunk) {
            n = (uint32_t)sizeof chunk;
        }
        if (!vmm_copy_from(p->pd, chunk, uptr + done, n)) {
            return -1;
        }
        if (b != NULL) {
            box_log_write(b, chunk, n);
        } else {
            for (uint32_t i = 0; i < n; i++) {
                console_putc(chunk[i]);
            }
        }
        done += n;
    }
    return (int)done;
}

static int do_sbrk(Process *p, int delta) {
    if (delta < 0) {
        return -1;
    }
    uint32_t old = p->brk;
    uint32_t next = old + (uint32_t)delta;
    if (next < old || next > USER_HEAP_LIMIT) {
        return -1;
    }
    uint32_t first = (old + PAGE_SIZE - 1u) & ~(PAGE_SIZE - 1u);
    uint32_t last = (next + PAGE_SIZE - 1u) & ~(PAGE_SIZE - 1u);
    for (uint32_t va = first; va < last; va += PAGE_SIZE) {
        if (!proc_alloc_user_page(p, va)) {
            for (uint32_t undo = first; undo < va; undo += PAGE_SIZE) {
                proc_free_user_page(p, undo);
            }
            return -1;
        }
    }
    p->brk = next;
    return (int)old;
}

static int do_spawn(Process *p, uint32_t name_ptr) {
    char name[FS_PATH_MAX];
    if (copy_user_cstr(p, name_ptr, name, sizeof name) < 0) {
        return -1;
    }
    int pid;
    if (p->box != 0) {
        char path[FS_PATH_MAX];
        if (name[0] == '/') {
            ksnprintf(path, sizeof path, "%s", name);
        } else {
            ksnprintf(path, sizeof path, "/bin/%s", name);
        }
        char norm[FS_PATH_MAX];
        if (fs_normalize(path, norm, sizeof norm) != 0) {
            return -1;
        }
        pid = proc_spawn_path(box_fs_for(p), norm, NULL, p->pid, p->box);
    } else {
        pid = proc_spawn_user(name, p->pid);
    }
    if (pid <= 0) {
        return -1;
    }
    Process *child = proc_find(pid);
    return child != NULL ? child->vpid : -1;
}

static int do_wait(Process *p, int vpid, uint32_t code_ptr) {
    int gpid = -1;
    if (vpid != -1) {
        gpid = -2;
        for (int i = 1; i < MAX_PROCS; i++) {
            Process *q = &procs[i];
            if (q->state != P_UNUSED && q->parent == p->pid && q->box == p->box &&
                q->vpid == vpid) {
                gpid = q->pid;
                break;
            }
        }
        if (gpid == -2) {
            return -1;
        }
    }
    int code = 0;
    int child_vpid = 0;
    int result = proc_wait_ex(gpid, &code, &child_vpid);
    if (result < 0) {
        return -1;
    }
    if (code_ptr != 0 && !vmm_copy_to(p->pd, code_ptr, &code, sizeof code)) {
        return -1;
    }
    return child_vpid;
}

static int do_args(Process *p, uint32_t buf, uint32_t cap) {
    uint32_t len = (uint32_t)strlen(p->args);
    if (cap == 0) {
        return (int)len;
    }
    uint32_t n = len < cap - 1 ? len : cap - 1;
    char tmp[PROC_ARGS_MAX];
    memcpy(tmp, p->args, n);
    tmp[n] = '\0';
    if (!vmm_copy_to(p->pd, buf, tmp, n + 1)) {
        return -1;
    }
    return (int)n;
}

static int do_fs_read(Process *p, uint32_t path_ptr, uint32_t buf, uint32_t len, uint32_t off) {
    char path[FS_PATH_MAX];
    if (copy_user_cstr(p, path_ptr, path, sizeof path) < 0) {
        return -1;
    }
    if (len > FS_IO_MAX) {
        len = FS_IO_MAX;
    }
    if (!vmm_user_range_ok(p->pd, buf, len, true)) {
        return -1;
    }
    Fs *fs = box_fs_for(p);
    char chunk[256];
    uint32_t done = 0;
    while (done < len) {
        uint32_t want = len - done;
        if (want > sizeof chunk) {
            want = (uint32_t)sizeof chunk;
        }
        int n = vfs_read(fs, path, off + done, chunk, want);
        if (n < 0) {
            return done > 0 ? (int)done : n;
        }
        if (n == 0) {
            break;
        }
        if (!vmm_copy_to(p->pd, buf + done, chunk, (size_t)n)) {
            return -1;
        }
        done += (uint32_t)n;
    }
    return (int)done;
}

static int do_fs_write(Process *p, uint32_t path_ptr, uint32_t buf, uint32_t len, uint32_t off) {
    char path[FS_PATH_MAX];
    if (copy_user_cstr(p, path_ptr, path, sizeof path) < 0) {
        return -1;
    }
    if (len > FS_IO_MAX) {
        len = FS_IO_MAX;
    }
    if (!vmm_user_range_ok(p->pd, buf, len, false)) {
        return -1;
    }
    Fs *fs = box_fs_for(p);
    FsStat st;
    int r = vfs_stat(fs, path, &st);
    if (r == FS_ENOENT) {
        r = vfs_create(fs, path);
        if (r != 0) {
            return r;
        }
    } else if (r != 0) {
        return r;
    } else if (st.type != FS_FILE) {
        return FS_EISDIR;
    }
    char chunk[256];
    uint32_t done = 0;
    while (done < len) {
        uint32_t want = len - done;
        if (want > sizeof chunk) {
            want = (uint32_t)sizeof chunk;
        }
        if (!vmm_copy_from(p->pd, chunk, buf + done, want)) {
            return -1;
        }
        int n = vfs_write(fs, path, off + done, chunk, want);
        if (n < 0) {
            return done > 0 ? (int)done : n;
        }
        if (n == 0) {
            break;
        }
        done += (uint32_t)n;
    }
    return (int)done;
}

static int do_fs_stat(Process *p, uint32_t path_ptr, uint32_t out_ptr) {
    char path[FS_PATH_MAX];
    if (copy_user_cstr(p, path_ptr, path, sizeof path) < 0) {
        return -1;
    }
    FsStat st;
    int r = vfs_stat(box_fs_for(p), path, &st);
    if (r != 0) {
        return r;
    }
    uint32_t out[2] = {st.type, st.size};
    return vmm_copy_to(p->pd, out_ptr, out, sizeof out) ? 0 : -1;
}

static int do_fs_path_op(Process *p, uint32_t path_ptr, int op, uint32_t arg) {
    char path[FS_PATH_MAX];
    if (copy_user_cstr(p, path_ptr, path, sizeof path) < 0) {
        return -1;
    }
    Fs *fs = box_fs_for(p);
    switch (op) {
    case SYS_UNLINK:
        return vfs_unlink(fs, path);
    case SYS_MKDIR:
        return vfs_mkdir(fs, path);
    default:
        return vfs_truncate(fs, path, arg);
    }
}

static int do_fs_readdir(Process *p, uint32_t path_ptr, uint32_t index, uint32_t name_ptr,
                         uint32_t cap) {
    char path[FS_PATH_MAX];
    if (copy_user_cstr(p, path_ptr, path, sizeof path) < 0) {
        return -1;
    }
    char name[FS_NAME_MAX + 1];
    uint32_t type = 0;
    int r = vfs_readdir(box_fs_for(p), path, index, name, sizeof name, &type);
    if (r <= 0) {
        return r;
    }
    uint32_t len = (uint32_t)strlen(name) + 1u;
    if (len > cap) {
        return -1;
    }
    if (!vmm_copy_to(p->pd, name_ptr, name, len)) {
        return -1;
    }
    return (int)type;
}

static void syscall_dispatch(TrapFrame *tf) {
    Process *p = current;
    int a = (int)tf->ebx;
    int b = (int)tf->ecx;
    int c = (int)tf->edx;
    int d = (int)tf->esi;
    int ret = -1;
    switch ((int)tf->eax) {
    case SYS_EXIT:
        proc_exit(a);
    case SYS_WRITE:
        ret = do_write(p, a, (uint32_t)b, (uint32_t)c);
        break;
    case SYS_YIELD:
        schedule();
        ret = 0;
        break;
    case SYS_GETPID:
        ret = p->vpid;
        break;
    case SYS_SLEEP:
        if (a > 0) {
            sched_sleep((uint32_t)a);
        } else {
            schedule();
        }
        ret = 0;
        break;
    case SYS_SBRK:
        ret = do_sbrk(p, a);
        break;
    case SYS_TICKS:
        ret = (int)pit_ticks();
        break;
    case SYS_SPAWN:
        ret = do_spawn(p, (uint32_t)a);
        break;
    case SYS_WAIT:
        ret = do_wait(p, a, (uint32_t)b);
        break;
    case SYS_ARGS:
        ret = do_args(p, (uint32_t)a, (uint32_t)b);
        break;
    case SYS_FREAD:
        ret = do_fs_read(p, (uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d);
        break;
    case SYS_FWRITE:
        ret = do_fs_write(p, (uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d);
        break;
    case SYS_FSTAT:
        ret = do_fs_stat(p, (uint32_t)a, (uint32_t)b);
        break;
    case SYS_UNLINK:
    case SYS_MKDIR:
        ret = do_fs_path_op(p, (uint32_t)a, (int)tf->eax, 0);
        break;
    case SYS_FTRUNC:
        ret = do_fs_path_op(p, (uint32_t)a, SYS_FTRUNC, (uint32_t)b);
        break;
    case SYS_READDIR:
        ret = do_fs_readdir(p, (uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d);
        break;
    default:
        ret = -1;
        break;
    }
    tf->eax = (uint32_t)ret;
}

void syscall_init(void) {
    trap_set_syscall_handler(syscall_dispatch);
}
