#ifndef BOXOS_FS_OVERLAY_H
#define BOXOS_FS_OVERLAY_H

#include "fs/vfs.h"

#define OVL_MAX_LAYERS 8
#define OVL_NAME_MAX 27

Fs *overlay_create(Fs *upper, Fs *const *lowers, int nlowers);
Fs *overlay_layer(Fs *ovl, int index);
int overlay_layer_count(Fs *ovl);

#endif
