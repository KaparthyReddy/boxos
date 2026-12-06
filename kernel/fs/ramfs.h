#ifndef BOXOS_FS_RAMFS_H
#define BOXOS_FS_RAMFS_H

#include <stdint.h>

#include "fs/vfs.h"

Fs *ramfs_create(uint32_t limit);
void ramfs_set_limit(Fs *fs, uint32_t limit);
uint32_t ramfs_used(Fs *fs);
uint32_t ramfs_node_count(Fs *fs);

#endif
