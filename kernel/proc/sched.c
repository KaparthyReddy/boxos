#include "proc/process.h"

#include "arch/gdt.h"
#include "arch/irq.h"
#include "arch/pit.h"
#include "box/box.h"
#include "mm/vmm.h"
#include "panic.h"

static int last_slot;
static uint32_t switch_count;
static volatile bool in_idle;

uint32_t sched_switches(void) {
    return switch_count;
}

void schedule(void) {
    uint32_t flags = irq_save();
    Process *prev = current;
    if (prev->state == P_RUNNING) {
        prev->state = P_RUNNABLE;
    }
    Process *next = NULL;
    for (int n = 1; n <= MAX_PROCS; n++) {
        int slot = (last_slot + n) % MAX_PROCS;
        if (procs[slot].state == P_RUNNABLE) {
            next = &procs[slot];
            last_slot = slot;
            break;
        }
    }
    if (next == NULL) {
        next = &procs[0];
    }
    next->state = P_RUNNING;
    if (next != prev) {
        switch_count++;
        current = next;
        tss_set_kernel_stack(next->kstack_top);
        vmm_switch(next->pd);
        switch_context(&prev->esp, next->esp);
    }
    irq_restore(flags);
}

void sched_tick(TrapFrame *tf) {
    uint32_t now = pit_ticks();
    for (int i = 1; i < MAX_PROCS; i++) {
        if (procs[i].state == P_SLEEPING && (int32_t)(now - procs[i].wake_tick) >= 0) {
            procs[i].state = P_RUNNABLE;
        }
    }
    current->ticks++;
    bool user_mode = (tf->cs & 3u) == 3u;
    if (current->box != 0) {
        box_account_tick(current->box);
        if (user_mode && box_cpu_exceeded(current->box)) {
            box_note_cpu_kill(current->box);
            proc_exit(-9);
        }
    }
    if (user_mode || (current->pid == 0 && in_idle)) {
        schedule();
    }
}

void sched_sleep(uint32_t ticks) {
    if (current->pid == 0) {
        kpanic("the kernel main thread cannot sleep");
    }
    uint32_t flags = irq_save();
    current->wake_tick = pit_ticks() + ticks;
    current->state = P_SLEEPING;
    schedule();
    irq_restore(flags);
}

void sched_yield(void) {
    schedule();
}

void sched_idle_hlt(void) {
    in_idle = true;
    __asm__ volatile("sti\n hlt" : : : "memory");
    in_idle = false;
}

void sched_idle_loop(void) {
    for (;;) {
        proc_reap_detached();
        sched_idle_hlt();
    }
}
