#include "proc/process.h"

#include "arch/gdt.h"
#include "arch/irq.h"
#include "arch/pit.h"
#include "box/box.h"
#include "fs/vfs.h"
#include "lib/printf.h"
#include "lib/string.h"
#include "mm/heap.h"
#include "mm/pmm.h"
#include "mm/vmm.h"
#include "panic.h"
#include "proc/progs.h"

Process procs[MAX_PROCS];
Process *current;
static int next_pid = 1;

const char *pstate_name(PState state) {
    switch (state) {
    case P_UNUSED:
        return "unused";
    case P_RUNNABLE:
        return "runnable";
    case P_RUNNING:
        return "running";
    case P_SLEEPING:
        return "sleeping";
    case P_WAITING:
        return "waiting";
    case P_ZOMBIE:
        return "zombie";
    }
    return "?";
}

static void user_fault(TrapFrame *tf) {
    Process *p = current;
    char msg[160];
    int n = ksnprintf(msg, sizeof msg, "process %d (%s) killed: exception %u at eip=%08x", p->vpid,
                      p->name, tf->vector, tf->eip);
    if (tf->vector == 14 && n > 0 && n < (int)sizeof msg) {
        uint32_t cr2 = 0;
        __asm__ volatile("mov %%cr2, %0" : "=r"(cr2));
        ksnprintf(msg + n, sizeof msg - (size_t)n, " addr=%08x", cr2);
    }
    if (p->box != 0) {
        Box *b = box_get(p->box);
        if (b != NULL) {
            box_logf(b, "%s\n", msg);
        }
    } else {
        kprintf("%s\n", msg);
    }
    proc_exit(-11);
}

void proc_init(void) {
    memset(procs, 0, sizeof procs);
    Process *k = &procs[0];
    k->pid = 0;
    k->vpid = 0;
    k->parent = -1;
    k->state = P_RUNNING;
    strncpy(k->name, "kernel", PROC_NAME_MAX - 1);
    k->pd = vmm_kernel_pd();
    k->kstack_top = 0x90000;
    current = k;
    next_pid = 1;
    trap_set_user_fault_handler(user_fault);
    pit_set_hook(sched_tick);
}

Process *proc_find(int pid) {
    for (int i = 0; i < MAX_PROCS; i++) {
        if (procs[i].state != P_UNUSED && procs[i].pid == pid) {
            return &procs[i];
        }
    }
    return NULL;
}

Process *proc_at(int index) {
    if (index < 0 || index >= MAX_PROCS || procs[index].state == P_UNUSED) {
        return NULL;
    }
    return &procs[index];
}

int proc_count(void) {
    int n = 0;
    for (int i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != P_UNUSED) {
            n++;
        }
    }
    return n;
}

static Process *proc_alloc(const char *name, int parent) {
    for (int i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != P_UNUSED) {
            continue;
        }
        Process *p = &procs[i];
        memset(p, 0, sizeof *p);
        uint32_t ks = pmm_alloc_contiguous(KSTACK_FRAMES);
        if (ks == 0) {
            return NULL;
        }
        p->pid = next_pid++;
        p->vpid = p->pid;
        p->parent = parent;
        p->kstack = ks;
        p->kstack_top = ks + KSTACK_FRAMES * PAGE_SIZE;
        p->pd = vmm_kernel_pd();
        strncpy(p->name, name, PROC_NAME_MAX - 1);
        return p;
    }
    return NULL;
}

static void proc_release(Process *p) {
    if (p->box != 0 && p->pages > 0) {
        box_uncharge_pages(p->box, p->pages);
    }
    if (p->pd != 0 && p->pd != vmm_kernel_pd()) {
        vmm_destroy_space(p->pd);
    }
    if (p->kstack != 0) {
        for (uint32_t i = 0; i < KSTACK_FRAMES; i++) {
            pmm_free_frame(p->kstack + i * PAGE_SIZE);
        }
    }
    memset(p, 0, sizeof *p);
}

static void init_kstack(Process *p) {
    uint32_t *sp = (uint32_t *)(uintptr_t)p->kstack_top;
    *--sp = (uint32_t)(uintptr_t)proc_first_run;
    *--sp = 0;
    *--sp = 0;
    *--sp = 0;
    *--sp = 0;
    p->esp = (uint32_t)(uintptr_t)sp;
}

bool proc_alloc_user_page(Process *p, uint32_t virt) {
    if (p->mem_limit != 0 && p->pages >= p->mem_limit) {
        return false;
    }
    if (p->box != 0 && !box_charge_page(p->box)) {
        return false;
    }
    if (!vmm_map_alloc(p->pd, virt, PTE_USER | PTE_WRITE)) {
        if (p->box != 0) {
            box_uncharge_pages(p->box, 1);
        }
        return false;
    }
    p->pages++;
    return true;
}

void proc_free_user_page(Process *p, uint32_t virt) {
    if (vmm_unmap(p->pd, virt) && p->pages > 0) {
        p->pages--;
        if (p->box != 0) {
            box_uncharge_pages(p->box, 1);
        }
    }
}

int proc_spawn_image(const uint8_t *code, size_t size, const char *name, const char *args,
                     int parent, int box) {
    if (code == NULL || size == 0 || size > PROC_IMAGE_MAX) {
        return -1;
    }
    uint32_t flags = irq_save();
    if (box != 0) {
        int chk = box_check_spawn(box);
        if (chk != 0) {
            irq_restore(flags);
            return chk;
        }
    }
    Process *p = proc_alloc(name, parent);
    if (p == NULL) {
        irq_restore(flags);
        return -1;
    }
    p->box = box;
    p->pd = vmm_create_space();
    if (p->pd == 0) {
        p->pd = vmm_kernel_pd();
        proc_release(p);
        irq_restore(flags);
        return -1;
    }
    uint32_t image_pages = (uint32_t)((size + PAGE_SIZE - 1) / PAGE_SIZE) + 1u;
    bool ok = true;
    for (uint32_t i = 0; ok && i < image_pages; i++) {
        ok = proc_alloc_user_page(p, USER_BASE + i * PAGE_SIZE);
    }
    for (uint32_t i = 0; ok && i < USER_STACK_PAGES; i++) {
        ok = proc_alloc_user_page(p, USER_TOP - (i + 1u) * PAGE_SIZE);
    }
    if (ok) {
        ok = vmm_copy_to(p->pd, USER_BASE, code, size);
    }
    if (!ok) {
        proc_release(p);
        irq_restore(flags);
        return -1;
    }
    p->user = true;
    p->user_entry = USER_BASE;
    p->user_esp = USER_TOP - 16u;
    p->brk = USER_HEAP_BASE;
    p->vpid = box != 0 ? box_next_vpid(box) : p->pid;
    if (args != NULL) {
        strncpy(p->args, args, PROC_ARGS_MAX - 1);
    }
    init_kstack(p);
    p->state = P_RUNNABLE;
    if (box != 0) {
        box_on_spawn(box, p->pid);
    }
    int pid = p->pid;
    irq_restore(flags);
    return pid;
}

int proc_spawn_user(const char *prog_name, int parent) {
    const Program *prog = prog_find(prog_name);
    if (prog == NULL) {
        return -1;
    }
    return proc_spawn_image(prog->start, (size_t)(prog->end - prog->start), prog_name, NULL,
                            parent, 0);
}

int proc_spawn_path(Fs *fs, const char *path, const char *args, int parent, int box) {
    FsStat st;
    int r = vfs_stat(fs, path, &st);
    if (r != 0) {
        return r;
    }
    if (st.type != FS_FILE) {
        return FS_EISDIR;
    }
    if (st.size == 0 || st.size > PROC_IMAGE_MAX) {
        return FS_EINVAL;
    }
    uint8_t *data = NULL;
    uint32_t size = 0;
    r = vfs_read_all(fs, path, &data, &size);
    if (r != 0) {
        return r;
    }
    const char *base = path;
    for (const char *q = path; *q != '\0'; q++) {
        if (*q == '/') {
            base = q + 1;
        }
    }
    int pid = proc_spawn_image(data, size, base, args, parent, box);
    kfree(data);
    return pid;
}

int proc_spawn_kthread(const char *name, void (*fn)(void *), void *arg, int parent) {
    uint32_t flags = irq_save();
    Process *p = proc_alloc(name, parent);
    if (p == NULL) {
        irq_restore(flags);
        return -1;
    }
    p->user = false;
    p->kentry = fn;
    p->karg = arg;
    init_kstack(p);
    p->state = P_RUNNABLE;
    int pid = p->pid;
    irq_restore(flags);
    return pid;
}

void proc_start(void) {
    Process *p = current;
    if (p->user) {
        enter_user(p->user_entry, p->user_esp);
    }
    __asm__ volatile("sti");
    p->kentry(p->karg);
    proc_exit(0);
}

static void proc_teardown(Process *p, int code) {
    p->exit_code = code;
    if (p->pd != vmm_kernel_pd()) {
        if (p == current) {
            vmm_switch(vmm_kernel_pd());
        }
        vmm_destroy_space(p->pd);
        p->pd = vmm_kernel_pd();
    }
    if (p->box != 0 && p->pages > 0) {
        box_uncharge_pages(p->box, p->pages);
    }
    p->pages = 0;
    for (int i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state != P_UNUSED && procs[i].parent == p->pid) {
            procs[i].parent = -1;
        }
    }
    Process *parent = proc_find(p->parent);
    if (parent == NULL) {
        p->parent = -1;
    } else if (parent->state == P_WAITING &&
               (parent->waiting_for == -1 || parent->waiting_for == p->pid)) {
        parent->state = P_RUNNABLE;
    }
    p->state = P_ZOMBIE;
    if (p->box != 0) {
        box_on_exit(p->box, p->pid, code);
    }
}

void proc_exit(int code) {
    irq_save();
    Process *p = current;
    if (p->pid == 0) {
        kpanic("the kernel main thread cannot exit");
    }
    proc_teardown(p, code);
    schedule();
    kpanic("zombie process was scheduled again");
}

void proc_kill(Process *p, int code) {
    if (p == NULL || p->pid == 0 || p->state == P_UNUSED || p->state == P_ZOMBIE) {
        return;
    }
    uint32_t flags = irq_save();
    if (p == current) {
        irq_restore(flags);
        proc_exit(code);
    }
    proc_teardown(p, code);
    irq_restore(flags);
}

void proc_reap_detached(void) {
    uint32_t flags = irq_save();
    for (int i = 1; i < MAX_PROCS; i++) {
        Process *q = &procs[i];
        if (q->state == P_ZOMBIE && q->parent == -1 && q != current) {
            proc_release(q);
        }
    }
    irq_restore(flags);
}

void proc_reap_box(int box) {
    uint32_t flags = irq_save();
    for (int i = 1; i < MAX_PROCS; i++) {
        Process *q = &procs[i];
        if (q->state == P_ZOMBIE && q->box == box && q != current) {
            proc_release(q);
        }
    }
    irq_restore(flags);
}

int proc_wait_ex(int pid, int *code, int *vpid_out) {
    Process *me = current;
    for (;;) {
        uint32_t flags = irq_save();
        bool have_child = false;
        for (int i = 1; i < MAX_PROCS; i++) {
            Process *q = &procs[i];
            if (q->state == P_UNUSED || q->parent != me->pid) {
                continue;
            }
            if (pid != -1 && q->pid != pid) {
                continue;
            }
            have_child = true;
            if (q->state == P_ZOMBIE) {
                int child = q->pid;
                if (code != NULL) {
                    *code = q->exit_code;
                }
                if (vpid_out != NULL) {
                    *vpid_out = q->vpid;
                }
                proc_release(q);
                irq_restore(flags);
                return child;
            }
        }
        if (!have_child) {
            irq_restore(flags);
            return -1;
        }
        if (me->pid == 0) {
            proc_reap_detached();
            sched_idle_hlt();
            irq_restore(flags);
            continue;
        }
        me->waiting_for = pid;
        me->state = P_WAITING;
        schedule();
        irq_restore(flags);
    }
}

int proc_wait(int pid, int *code) {
    return proc_wait_ex(pid, code, NULL);
}
