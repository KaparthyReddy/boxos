#include "proc/syscall.h"

#include "arch/isr.h"
#include "arch/pit.h"
#include "console.h"
#include "mm/vmm.h"
#include "proc/process.h"
#include "proc/sysnums.h"

#define WRITE_MAX 4096u
#define NAME_MAX_LEN 16

static int copy_user_string(Process *p, uint32_t uptr, char *out, int max) {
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
        for (uint32_t i = 0; i < n; i++) {
            console_putc(chunk[i]);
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
    char name[NAME_MAX_LEN];
    if (copy_user_string(p, name_ptr, name, NAME_MAX_LEN) < 0) {
        return -1;
    }
    return proc_spawn_user(name, p->pid);
}

static int do_wait(Process *p, int pid, uint32_t code_ptr) {
    int code = 0;
    int result = proc_wait(pid, &code);
    if (result >= 0 && code_ptr != 0 && !vmm_copy_to(p->pd, code_ptr, &code, sizeof code)) {
        return -1;
    }
    return result;
}

static void syscall_dispatch(TrapFrame *tf) {
    Process *p = current;
    int a = (int)tf->ebx;
    int b = (int)tf->ecx;
    int c = (int)tf->edx;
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
        ret = p->pid;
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
    default:
        ret = -1;
        break;
    }
    tf->eax = (uint32_t)ret;
}

void syscall_init(void) {
    trap_set_syscall_handler(syscall_dispatch);
}
