#include "box/registry.h"

#include "box/errors.h"
#include "fs/image.h"
#include "fs/images.h"
#include "fs/ramfs.h"
#include "lib/string.h"

typedef struct {
    bool used;
    char name[REG_NAME_MAX];
    char parent[REG_NAME_MAX];
    Fs *fs;
} Committed;

static Committed committed[REG_MAX_COMMITTED];

bool registry_name_ok(const char *name) {
    size_t n = strlen(name);
    if (n == 0 || n >= REG_NAME_MAX || name[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = name[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                  c == '_' || c == '-' || c == '.';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static Committed *find_committed(const char *name) {
    for (int i = 0; i < REG_MAX_COMMITTED; i++) {
        if (committed[i].used && strcmp(committed[i].name, name) == 0) {
            return &committed[i];
        }
    }
    return NULL;
}

bool registry_is_builtin(const char *name) {
    return image_find(name) != NULL;
}

bool registry_exists(const char *name) {
    return registry_is_builtin(name) || find_committed(name) != NULL;
}

int registry_open(const char *name, Fs **out) {
    const BuiltinImage *bi = image_find(name);
    if (bi != NULL) {
        int err = 0;
        Fs *fs = imagefs_open(bi->start, (uint32_t)(bi->end - bi->start), &err);
        if (fs == NULL) {
            return BOX_ENOIMAGE;
        }
        *out = fs;
        return 0;
    }
    Committed *c = find_committed(name);
    if (c == NULL) {
        return BOX_ENOIMAGE;
    }
    *out = fs_ref(c->fs);
    return 0;
}

int registry_commit(const char *name, const char *parent, Fs *snapshot) {
    if (!registry_name_ok(name) || registry_is_builtin(name)) {
        return BOX_ENAME;
    }
    Committed *slot = find_committed(name);
    if (slot == NULL) {
        for (int i = 0; i < REG_MAX_COMMITTED; i++) {
            if (!committed[i].used) {
                slot = &committed[i];
                break;
            }
        }
        if (slot == NULL) {
            return BOX_ENOSLOT;
        }
    } else {
        fs_put(slot->fs);
    }
    memset(slot, 0, sizeof *slot);
    slot->used = true;
    strncpy(slot->name, name, REG_NAME_MAX - 1);
    strncpy(slot->parent, parent, REG_NAME_MAX - 1);
    slot->fs = snapshot;
    return 0;
}

int registry_remove(const char *name) {
    if (registry_is_builtin(name)) {
        return BOX_EBUILTIN;
    }
    Committed *c = find_committed(name);
    if (c == NULL) {
        return BOX_ENOIMAGE;
    }
    fs_put(c->fs);
    memset(c, 0, sizeof *c);
    return 0;
}

static int totals_rec(Fs *fs, const char *path, uint32_t *files, uint32_t *bytes, int depth) {
    if (depth > 16) {
        return FS_ENAMETOOLONG;
    }
    for (uint32_t i = 0;; i++) {
        char name[FS_NAME_MAX + 1];
        uint32_t type = 0;
        int r = vfs_readdir(fs, path, i, name, sizeof name, &type);
        if (r < 0) {
            return r;
        }
        if (r == 0) {
            return 0;
        }
        char child[FS_PATH_MAX];
        r = fs_join(path, name, child, sizeof child);
        if (r != 0) {
            return r;
        }
        if (type == FS_DIR) {
            r = totals_rec(fs, child, files, bytes, depth + 1);
            if (r != 0) {
                return r;
            }
        } else {
            FsStat st;
            r = vfs_stat(fs, child, &st);
            if (r != 0) {
                return r;
            }
            (*files)++;
            *bytes += st.size;
        }
    }
}

int registry_totals(Fs *fs, uint32_t *files, uint32_t *bytes) {
    *files = 0;
    *bytes = 0;
    return totals_rec(fs, "/", files, bytes, 0);
}

bool registry_info(int index, ImageInfo *out) {
    memset(out, 0, sizeof *out);
    if (index < 0) {
        return false;
    }
    int builtin_count = (int)image_count();
    if (index < builtin_count) {
        const BuiltinImage *bi = image_at((size_t)index);
        strncpy(out->name, bi->name, REG_NAME_MAX - 1);
        out->builtin = true;
        Fs *fs = NULL;
        if (registry_open(bi->name, &fs) == 0) {
            registry_totals(fs, &out->files, &out->bytes);
            fs_put(fs);
        }
        return true;
    }
    int want = index - builtin_count;
    for (int i = 0; i < REG_MAX_COMMITTED; i++) {
        if (!committed[i].used) {
            continue;
        }
        if (want == 0) {
            strncpy(out->name, committed[i].name, REG_NAME_MAX - 1);
            strncpy(out->parent, committed[i].parent, REG_NAME_MAX - 1);
            registry_totals(committed[i].fs, &out->files, &out->bytes);
            return true;
        }
        want--;
    }
    return false;
}
