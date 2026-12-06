#include "fs/image.h"

#include <stdbool.h>

#include "lib/crc32.h"
#include "lib/endian.h"
#include "lib/string.h"
#include "mm/heap.h"

typedef struct {
    uint32_t parent;
    uint8_t type;
    uint8_t name_len;
    uint32_t offset;
    uint32_t size;
    const uint8_t *name;
} ImgEntry;

typedef struct {
    const uint8_t *blob;
    uint32_t len;
    uint32_t count;
} ImageFs;

static void entry_get(const uint8_t *blob, uint32_t i, ImgEntry *e) {
    const uint8_t *p = blob + IMAGE_HEADER_SIZE + (size_t)i * IMAGE_ENTRY_SIZE;
    e->parent = rd32(p);
    e->type = p[4];
    e->name_len = p[5];
    e->offset = rd32(p + 8);
    e->size = rd32(p + 12);
    e->name = p + 16;
}

const char *image_strerror(int err) {
    switch (err) {
    case IMG_OK:
        return "ok";
    case IMG_ETOOSHORT:
        return "image too short";
    case IMG_EMAGIC:
        return "bad magic";
    case IMG_ESIZE:
        return "size mismatch";
    case IMG_ECRC:
        return "checksum mismatch";
    case IMG_ECOUNT:
        return "bad entry count";
    case IMG_EROOT:
        return "bad root entry";
    case IMG_EPARENT:
        return "bad parent reference";
    case IMG_ETYPE:
        return "bad entry type";
    case IMG_ENAME:
        return "bad entry name";
    case IMG_EDATA:
        return "bad data range";
    case IMG_EDUP:
        return "duplicate name";
    default:
        return "unknown error";
    }
}

static bool name_ok(const ImgEntry *e) {
    if (e->name_len == 0 || e->name_len > IMAGE_NAME_MAX) {
        return false;
    }
    for (uint32_t i = 0; i < e->name_len; i++) {
        if (e->name[i] == '\0' || e->name[i] == '/') {
            return false;
        }
    }
    for (uint32_t i = e->name_len; i < 32; i++) {
        if (e->name[i] != '\0') {
            return false;
        }
    }
    if (e->name_len == 1 && e->name[0] == '.') {
        return false;
    }
    if (e->name_len == 2 && e->name[0] == '.' && e->name[1] == '.') {
        return false;
    }
    if (e->name_len >= 4 && memcmp(e->name, ".wh.", 4) == 0) {
        return false;
    }
    return true;
}

int image_validate(const uint8_t *blob, uint32_t len, uint32_t *count_out) {
    if (len < IMAGE_HEADER_SIZE + IMAGE_ENTRY_SIZE) {
        return IMG_ETOOSHORT;
    }
    if (memcmp(blob, "BXI1", 4) != 0) {
        return IMG_EMAGIC;
    }
    uint32_t count = rd32(blob + 4);
    uint32_t total = rd32(blob + 8);
    uint32_t crc = rd32(blob + 12);
    if (total != len) {
        return IMG_ESIZE;
    }
    if (count == 0 || count > IMAGE_MAX_ENTRIES) {
        return IMG_ECOUNT;
    }
    uint32_t table_end = IMAGE_HEADER_SIZE + count * IMAGE_ENTRY_SIZE;
    if (table_end > len) {
        return IMG_ECOUNT;
    }
    if (crc32(blob + IMAGE_HEADER_SIZE, len - IMAGE_HEADER_SIZE) != crc) {
        return IMG_ECRC;
    }
    ImgEntry root;
    entry_get(blob, 0, &root);
    if (root.parent != IMAGE_NO_PARENT || root.type != FS_DIR || root.name_len != 0) {
        return IMG_EROOT;
    }
    for (uint32_t i = 1; i < count; i++) {
        ImgEntry e;
        entry_get(blob, i, &e);
        if (e.parent >= i) {
            return IMG_EPARENT;
        }
        ImgEntry parent;
        entry_get(blob, e.parent, &parent);
        if (parent.type != FS_DIR) {
            return IMG_EPARENT;
        }
        if (e.type != FS_FILE && e.type != FS_DIR) {
            return IMG_ETYPE;
        }
        if (!name_ok(&e)) {
            return IMG_ENAME;
        }
        if (e.type == FS_DIR) {
            if (e.offset != 0 || e.size != 0) {
                return IMG_EDATA;
            }
        } else if (e.offset < table_end || e.offset > len || e.size > len - e.offset) {
            return IMG_EDATA;
        }
        for (uint32_t j = 1; j < i; j++) {
            ImgEntry other;
            entry_get(blob, j, &other);
            if (other.parent == e.parent && other.name_len == e.name_len &&
                memcmp(other.name, e.name, e.name_len) == 0) {
                return IMG_EDUP;
            }
        }
    }
    if (count_out != NULL) {
        *count_out = count;
    }
    return IMG_OK;
}

static int find_child(const ImageFs *im, uint32_t dir, const char *name, size_t len) {
    for (uint32_t i = 1; i < im->count; i++) {
        ImgEntry e;
        entry_get(im->blob, i, &e);
        if (e.parent == dir && e.name_len == len && memcmp(e.name, name, len) == 0) {
            return (int)i;
        }
    }
    return -1;
}

static int img_lookup(const ImageFs *im, const char *path) {
    int cur = 0;
    const char *p = path;
    while (*p == '/') {
        p++;
    }
    while (*p != '\0') {
        const char *end = p;
        while (*end != '\0' && *end != '/') {
            end++;
        }
        ImgEntry e;
        entry_get(im->blob, (uint32_t)cur, &e);
        if (e.type != FS_DIR) {
            return -1;
        }
        cur = find_child(im, (uint32_t)cur, p, (size_t)(end - p));
        if (cur < 0) {
            return -1;
        }
        p = end;
        while (*p == '/') {
            p++;
        }
    }
    return cur;
}

static int img_stat(Fs *fs, const char *path, FsStat *st) {
    ImageFs *im = fs->priv;
    int idx = img_lookup(im, path);
    if (idx < 0) {
        return FS_ENOENT;
    }
    ImgEntry e;
    entry_get(im->blob, (uint32_t)idx, &e);
    st->type = e.type;
    st->size = e.type == FS_FILE ? e.size : 0;
    return 0;
}

static int img_read(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len) {
    ImageFs *im = fs->priv;
    int idx = img_lookup(im, path);
    if (idx < 0) {
        return FS_ENOENT;
    }
    ImgEntry e;
    entry_get(im->blob, (uint32_t)idx, &e);
    if (e.type != FS_FILE) {
        return FS_EISDIR;
    }
    if (off >= e.size || len == 0) {
        return 0;
    }
    uint32_t avail = e.size - off;
    uint32_t take = len < avail ? len : avail;
    memcpy(buf, im->blob + e.offset + off, take);
    return (int)take;
}

static int img_readdir(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap,
                       uint32_t *type) {
    ImageFs *im = fs->priv;
    int dir = img_lookup(im, path);
    if (dir < 0) {
        return FS_ENOENT;
    }
    ImgEntry d;
    entry_get(im->blob, (uint32_t)dir, &d);
    if (d.type != FS_DIR) {
        return FS_ENOTDIR;
    }
    for (uint32_t i = 1; i < im->count; i++) {
        ImgEntry e;
        entry_get(im->blob, i, &e);
        if (e.parent != (uint32_t)dir) {
            continue;
        }
        if (index == 0) {
            if (cap > 0) {
                uint32_t n = e.name_len < cap - 1 ? e.name_len : cap - 1;
                memcpy(name, e.name, n);
                name[n] = '\0';
            }
            if (type != NULL) {
                *type = e.type;
            }
            return 1;
        }
        index--;
    }
    return 0;
}

static int img_write(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len) {
    (void)fs;
    (void)path;
    (void)off;
    (void)buf;
    (void)len;
    return FS_EROFS;
}

static int img_create(Fs *fs, const char *path, uint32_t type) {
    (void)fs;
    (void)path;
    (void)type;
    return FS_EROFS;
}

static int img_unlink(Fs *fs, const char *path) {
    (void)fs;
    (void)path;
    return FS_EROFS;
}

static int img_truncate(Fs *fs, const char *path, uint32_t size) {
    (void)fs;
    (void)path;
    (void)size;
    return FS_EROFS;
}

static void img_destroy(Fs *fs) {
    kfree(fs->priv);
    kfree(fs);
}

static const FsOps imagefs_ops = {
    img_stat, img_read, img_write, img_create,
    img_unlink, img_truncate, img_readdir, img_destroy,
};

Fs *imagefs_open(const uint8_t *blob, uint32_t len, int *err) {
    uint32_t count = 0;
    int r = image_validate(blob, len, &count);
    if (err != NULL) {
        *err = r;
    }
    if (r != IMG_OK) {
        return NULL;
    }
    Fs *fs = kzalloc(sizeof *fs);
    ImageFs *im = kzalloc(sizeof *im);
    if (fs == NULL || im == NULL) {
        kfree(fs);
        kfree(im);
        if (err != NULL) {
            *err = IMG_ECOUNT;
        }
        return NULL;
    }
    im->blob = blob;
    im->len = len;
    im->count = count;
    fs->ops = &imagefs_ops;
    fs->kind = "image";
    fs->priv = im;
    fs->refs = 1;
    return fs;
}
