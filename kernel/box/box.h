#ifndef BOXOS_BOX_BOX_H
#define BOXOS_BOX_BOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "box/errors.h"
#include "fs/vfs.h"
#include "proc/process.h"

#define BOX_MAX 16
#define BOX_NAME_MAX 24
#define BOX_LOG_MAX 8192

typedef struct {
    uint32_t mem_kb;
    uint32_t pids;
    uint32_t cpu_ticks;
    uint32_t disk_kb;
} BoxLimits;

typedef enum {
    BOX_FREE = 0,
    BOX_RUNNING,
    BOX_EXITED
} BoxState;

typedef struct Box {
    int id;
    BoxState state;
    char name[BOX_NAME_MAX];
    char image[BOX_NAME_MAX];
    char command[PROC_NAME_MAX];
    Fs *root;
    Fs *upper;
    BoxLimits limits;
    int next_vpid;
    uint32_t live;
    uint32_t mem_pages;
    uint32_t cpu_ticks;
    uint32_t created_tick;
    int init_pid;
    bool init_done;
    int init_code;
    bool cpu_killed;
    bool stopped;
    char *log;
    uint32_t log_len;
    bool log_truncated;
} Box;

void box_init(void);
Fs *box_host_root(void);
Fs *box_fs_for(const Process *p);

Box *box_create(const char *image, const char *name, const BoxLimits *limits, int *err);
Box *box_get(int id);
Box *box_find(const char *ref);
Box *box_at(int index);
int box_count(void);

int box_spawn(Box *b, const char *prog, const char *args, int parent, int *pid_out);
void box_stop(Box *b);
int box_remove(Box *b);
bool box_wait_exit(Box *b, uint32_t timeout_ticks);
int box_snapshot(Box *b, Fs **out);
uint32_t box_mem_kb(const Box *b);

void box_log_write(Box *b, const char *s, size_t n);
void box_logf(Box *b, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

bool box_charge_page(int id);
void box_uncharge_pages(int id, uint32_t n);
int box_check_spawn(int id);
int box_next_vpid(int id);
void box_on_spawn(int id, int pid);
void box_on_exit(int id, int pid, int code);
void box_account_tick(int id);
bool box_cpu_exceeded(int id);
void box_note_cpu_kill(int id);

#endif
