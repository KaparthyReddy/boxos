#ifndef BOXOS_PROC_PROCESS_H
#define BOXOS_PROC_PROCESS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "arch/isr.h"
#include "fs/vfs.h"

#define MAX_PROCS 32
#define KSTACK_FRAMES 2
#define USER_STACK_PAGES 4
#define USER_HEAP_BASE 0x41000000u
#define USER_HEAP_LIMIT 0x7F000000u
#define PROC_NAME_MAX 16
#define PROC_ARGS_MAX 64
#define PROC_IMAGE_MAX (256u * 1024u)

typedef enum {
    P_UNUSED = 0,
    P_RUNNABLE,
    P_RUNNING,
    P_SLEEPING,
    P_WAITING,
    P_ZOMBIE
} PState;

typedef struct Process {
    int pid;
    int vpid;
    int parent;
    PState state;
    char name[PROC_NAME_MAX];
    char args[PROC_ARGS_MAX];
    uint32_t pd;
    uint32_t esp;
    uint32_t kstack;
    uint32_t kstack_top;
    bool user;
    uint32_t user_entry;
    uint32_t user_esp;
    void (*kentry)(void *);
    void *karg;
    uint32_t wake_tick;
    int waiting_for;
    int exit_code;
    uint32_t brk;
    uint32_t pages;
    uint32_t mem_limit;
    uint32_t ticks;
    int box;
} Process;

extern Process procs[MAX_PROCS];
extern Process *current;

void proc_init(void);
int proc_spawn_user(const char *prog_name, int parent);
int proc_spawn_image(const uint8_t *code, size_t size, const char *name, const char *args,
                     int parent, int box);
int proc_spawn_path(Fs *fs, const char *path, const char *args, int parent, int box);
int proc_spawn_kthread(const char *name, void (*fn)(void *), void *arg, int parent);
int proc_wait(int pid, int *code);
int proc_wait_ex(int pid, int *code, int *vpid_out);
__attribute__((noreturn)) void proc_exit(int code);
void proc_kill(Process *p, int code);
Process *proc_find(int pid);
Process *proc_at(int index);
int proc_count(void);
void proc_reap_detached(void);
void proc_reap_box(int box);
bool proc_alloc_user_page(Process *p, uint32_t virt);
void proc_free_user_page(Process *p, uint32_t virt);
const char *pstate_name(PState state);

void schedule(void);
void sched_tick(TrapFrame *tf);
void sched_sleep(uint32_t ticks);
void sched_yield(void);
void sched_idle_hlt(void);
__attribute__((noreturn)) void sched_idle_loop(void);
uint32_t sched_switches(void);

void switch_context(uint32_t *old_esp, uint32_t new_esp);
void proc_first_run(void);
__attribute__((noreturn)) void enter_user(uint32_t entry, uint32_t user_esp);

#endif
