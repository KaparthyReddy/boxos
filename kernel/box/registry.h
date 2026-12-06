#ifndef BOXOS_BOX_REGISTRY_H
#define BOXOS_BOX_REGISTRY_H

#include <stdbool.h>
#include <stdint.h>

#include "fs/vfs.h"

#define REG_NAME_MAX 24
#define REG_MAX_COMMITTED 8

typedef struct {
    char name[REG_NAME_MAX];
    char parent[REG_NAME_MAX];
    bool builtin;
    uint32_t files;
    uint32_t bytes;
} ImageInfo;

bool registry_name_ok(const char *name);
bool registry_exists(const char *name);
bool registry_is_builtin(const char *name);
int registry_open(const char *name, Fs **out);
int registry_commit(const char *name, const char *parent, Fs *snapshot);
int registry_remove(const char *name);
bool registry_info(int index, ImageInfo *out);
int registry_totals(Fs *fs, uint32_t *files, uint32_t *bytes);

#endif
