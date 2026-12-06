#include "fs/images.h"

#include "fs/image.h"
#include "lib/printf.h"
#include "lib/string.h"

#define DECLARE_IMAGE(n)                              \
    extern const uint8_t _binary_##n##_bxi_start[];   \
    extern const uint8_t _binary_##n##_bxi_end[];
IMAGE_LIST(DECLARE_IMAGE)

#define IMAGE_ENTRY(n) {#n, _binary_##n##_bxi_start, _binary_##n##_bxi_end},
static const BuiltinImage images[] = {
    IMAGE_LIST(IMAGE_ENTRY)
};

const BuiltinImage *image_find(const char *name) {
    for (size_t i = 0; i < sizeof images / sizeof images[0]; i++) {
        if (strcmp(images[i].name, name) == 0) {
            return &images[i];
        }
    }
    return NULL;
}

size_t image_count(void) {
    return sizeof images / sizeof images[0];
}

const BuiltinImage *image_at(size_t index) {
    return index < image_count() ? &images[index] : NULL;
}

void images_report(void) {
    for (size_t i = 0; i < image_count(); i++) {
        const BuiltinImage *im = &images[i];
        uint32_t len = (uint32_t)(im->end - im->start);
        uint32_t count = 0;
        int r = image_validate(im->start, len, &count);
        if (r == IMG_OK) {
            kprintf("image %s: %u entries, %u bytes\n", im->name, count, len);
        } else {
            kprintf("image %s: INVALID (%s)\n", im->name, image_strerror(r));
        }
    }
}
