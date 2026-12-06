#ifndef BOXOS_FS_IMAGES_H
#define BOXOS_FS_IMAGES_H

#include <stddef.h>
#include <stdint.h>

#define IMAGE_LIST(X) \
    X(base)           \
    X(tiny)

typedef struct {
    const char *name;
    const uint8_t *start;
    const uint8_t *end;
} BuiltinImage;

const BuiltinImage *image_find(const char *name);
size_t image_count(void);
const BuiltinImage *image_at(size_t index);
void images_report(void);

#endif
