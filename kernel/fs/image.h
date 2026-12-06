#ifndef BOXOS_FS_IMAGE_H
#define BOXOS_FS_IMAGE_H

#include <stdint.h>

#include "fs/vfs.h"

#define IMAGE_HEADER_SIZE 16u
#define IMAGE_ENTRY_SIZE 48u
#define IMAGE_MAX_ENTRIES 1024u
#define IMAGE_NAME_MAX 27u
#define IMAGE_NO_PARENT 0xFFFFFFFFu

#define IMG_OK 0
#define IMG_ETOOSHORT (-1)
#define IMG_EMAGIC (-2)
#define IMG_ESIZE (-3)
#define IMG_ECRC (-4)
#define IMG_ECOUNT (-5)
#define IMG_EROOT (-6)
#define IMG_EPARENT (-7)
#define IMG_ETYPE (-8)
#define IMG_ENAME (-9)
#define IMG_EDATA (-10)
#define IMG_EDUP (-11)

int image_validate(const uint8_t *blob, uint32_t len, uint32_t *count_out);
const char *image_strerror(int err);
Fs *imagefs_open(const uint8_t *blob, uint32_t len, int *err);

#endif
