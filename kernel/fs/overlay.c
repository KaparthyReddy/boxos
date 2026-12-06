#include "fs/overlay.h"

#include <stdbool.h>

#include "lib/printf.h"
#include "lib/string.h"
#include "mm/heap.h"

#define OPAQUE_NAME ".wh..opq"

typedef struct {
    Fs *layers[OVL_MAX_LAYERS];
    int n;
} Overlay;

static const FsOps overlay_ops;

static bool internal_name(const char *name) {
    return strncmp(name, ".wh.", 4) == 0;
}

static bool has_internal_component(const char *path) {
    const char *p = path;
    while (*p != '\0') {
        while (*p == '/') {
            p++;
        }
        if (internal_name(p)) {
            return true;
        }
        while (*p != '\0' && *p != '/') {
            p++;
        }
    }
    return false;
}

static bool wh_path(const char *path, char *out, size_t cap) {
    char parent[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    if (fs_split(path, parent, sizeof parent, name, sizeof name) != 0) {
        return false;
    }
    if (strlen(name) > OVL_NAME_MAX) {
        return false;
    }
    char whname[FS_NAME_MAX + 1];
    ksnprintf(whname, sizeof whname, ".wh.%s", name);
    return fs_join(parent, whname, out, cap) == 0;
}

static bool has_whiteout(Fs *l, const char *path) {
    char wh[FS_PATH_MAX];
    FsStat st;
    return wh_path(path, wh, sizeof wh) && l->ops->stat(l, wh, &st) == 0;
}

static bool has_opaque(Fs *l, const char *dir) {
    char op[FS_PATH_MAX];
    FsStat st;
    return fs_join(dir, OPAQUE_NAME, op, sizeof op) == 0 && l->ops->stat(l, op, &st) == 0;
}

static bool blocked_at(Fs *l, const char *path, bool include_self) {
    size_t len = strlen(path);
    if (len <= 1) {
        return false;
    }
    char prefix[FS_PATH_MAX];
    for (size_t i = 1; i <= len; i++) {
        if (path[i] != '/' && path[i] != '\0') {
            continue;
        }
        memcpy(prefix, path, i);
        prefix[i] = '\0';
        bool full = i == len;
        if (has_whiteout(l, prefix)) {
            return true;
        }
        if ((!full || include_self) && has_opaque(l, prefix)) {
            return true;
        }
    }
    return false;
}

static int find_layer(Overlay *o, const char *path, FsStat *st) {
    for (int i = 0; i < o->n; i++) {
        Fs *l = o->layers[i];
        if (l->ops->stat(l, path, st) == 0) {
            return i;
        }
        if (blocked_at(l, path, true)) {
            return -1;
        }
    }
    return -1;
}

static bool lower_provides(Overlay *o, const char *path) {
    if (o->n < 2 || blocked_at(o->layers[0], path, false)) {
        return false;
    }
    FsStat st;
    for (int i = 1; i < o->n; i++) {
        Fs *l = o->layers[i];
        if (l->ops->stat(l, path, &st) == 0) {
            return true;
        }
        if (blocked_at(l, path, true)) {
            return false;
        }
    }
    return false;
}

static int ensure_upper_dir(Overlay *o, const char *dirpath) {
    size_t len = strlen(dirpath);
    if (len <= 1) {
        return 0;
    }
    Fs *up = o->layers[0];
    char prefix[FS_PATH_MAX];
    for (size_t i = 1; i <= len; i++) {
        if (dirpath[i] != '/' && dirpath[i] != '\0') {
            continue;
        }
        memcpy(prefix, dirpath, i);
        prefix[i] = '\0';
        FsStat st;
        if (up->ops->stat(up, prefix, &st) == 0) {
            if (st.type != FS_DIR) {
                return FS_ENOTDIR;
            }
            continue;
        }
        int r = up->ops->create(up, prefix, FS_DIR);
        if (r != 0) {
            return r;
        }
    }
    return 0;
}

static int copy_up_file(Overlay *o, const char *path, Fs *lower, uint32_t size) {
    Fs *up = o->layers[0];
    char parent[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    int r = fs_split(path, parent, sizeof parent, name, sizeof name);
    if (r != 0) {
        return r;
    }
    r = ensure_upper_dir(o, parent);
    if (r != 0) {
        return r;
    }
    r = up->ops->create(up, path, FS_FILE);
    if (r != 0) {
        return r;
    }
    uint8_t buf[512];
    uint32_t off = 0;
    while (off < size) {
        int n = lower->ops->read(lower, path, off, buf, sizeof buf);
        if (n <= 0) {
            r = n < 0 ? n : FS_EINVAL;
            up->ops->unlink(up, path);
            return r;
        }
        int w = up->ops->write(up, path, off, buf, (uint32_t)n);
        if (w != n) {
            r = w < 0 ? w : FS_ENOSPC;
            up->ops->unlink(up, path);
            return r;
        }
        off += (uint32_t)n;
    }
    return 0;
}

static int purge_internal(Fs *up, const char *dir) {
    uint32_t idx = 0;
    for (;;) {
        char nm[FS_NAME_MAX + 1];
        uint32_t ty = 0;
        int r = up->ops->readdir(up, dir, idx, nm, sizeof nm, &ty);
        if (r < 0) {
            return r;
        }
        if (r == 0) {
            return 0;
        }
        if (internal_name(nm)) {
            char child[FS_PATH_MAX];
            if (fs_join(dir, nm, child, sizeof child) != 0) {
                return FS_ENAMETOOLONG;
            }
            r = up->ops->unlink(up, child);
            if (r != 0) {
                return r;
            }
        } else {
            idx++;
        }
    }
}

static bool child_present(Fs *l, const char *dir, const char *name) {
    char child[FS_PATH_MAX];
    FsStat st;
    return fs_join(dir, name, child, sizeof child) == 0 && l->ops->stat(l, child, &st) == 0;
}

static bool child_whited(Fs *l, const char *dir, const char *name) {
    char whname[FS_NAME_MAX + 1];
    char child[FS_PATH_MAX];
    FsStat st;
    ksnprintf(whname, sizeof whname, ".wh.%s", name);
    return fs_join(dir, whname, child, sizeof child) == 0 && l->ops->stat(l, child, &st) == 0;
}

static int ovl_stat(Fs *fs, const char *path, FsStat *st) {
    if (has_internal_component(path)) {
        return FS_ENOENT;
    }
    return find_layer(fs->priv, path, st) < 0 ? FS_ENOENT : 0;
}

static int ovl_read(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len) {
    Overlay *o = fs->priv;
    if (has_internal_component(path)) {
        return FS_ENOENT;
    }
    FsStat st;
    int j = find_layer(o, path, &st);
    if (j < 0) {
        return FS_ENOENT;
    }
    return o->layers[j]->ops->read(o->layers[j], path, off, buf, len);
}

static int prepare_write(Overlay *o, const char *path) {
    if (has_internal_component(path)) {
        return FS_EINVAL;
    }
    FsStat st;
    int j = find_layer(o, path, &st);
    if (j < 0) {
        return FS_ENOENT;
    }
    if (st.type != FS_FILE) {
        return FS_EISDIR;
    }
    if (j == 0) {
        return 0;
    }
    return copy_up_file(o, path, o->layers[j], st.size);
}

static int ovl_write(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len) {
    Overlay *o = fs->priv;
    int r = prepare_write(o, path);
    if (r != 0) {
        return r;
    }
    Fs *up = o->layers[0];
    return up->ops->write(up, path, off, buf, len);
}

static int ovl_truncate(Fs *fs, const char *path, uint32_t size) {
    Overlay *o = fs->priv;
    int r = prepare_write(o, path);
    if (r != 0) {
        return r;
    }
    Fs *up = o->layers[0];
    return up->ops->truncate(up, path, size);
}

static int ovl_create(Fs *fs, const char *path, uint32_t type) {
    Overlay *o = fs->priv;
    Fs *up = o->layers[0];
    if (has_internal_component(path)) {
        return FS_EINVAL;
    }
    char parent[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    int r = fs_split(path, parent, sizeof parent, name, sizeof name);
    if (r != 0) {
        return r;
    }
    if (strlen(name) > OVL_NAME_MAX) {
        return FS_ENAMETOOLONG;
    }
    FsStat st;
    if (find_layer(o, path, &st) >= 0) {
        return FS_EEXIST;
    }
    if (find_layer(o, parent, &st) < 0) {
        return FS_ENOENT;
    }
    if (st.type != FS_DIR) {
        return FS_ENOTDIR;
    }
    r = ensure_upper_dir(o, parent);
    if (r != 0) {
        return r;
    }
    bool had_wh = false;
    char wh[FS_PATH_MAX];
    if (wh_path(path, wh, sizeof wh) && up->ops->stat(up, wh, &st) == 0) {
        had_wh = true;
        r = up->ops->unlink(up, wh);
        if (r != 0) {
            return r;
        }
    }
    r = up->ops->create(up, path, type);
    if (r != 0) {
        return r;
    }
    if (had_wh && type == FS_DIR) {
        char op[FS_PATH_MAX];
        if (fs_join(path, OPAQUE_NAME, op, sizeof op) != 0) {
            up->ops->unlink(up, path);
            return FS_ENAMETOOLONG;
        }
        r = up->ops->create(up, op, FS_FILE);
        if (r != 0) {
            up->ops->unlink(up, path);
            return r;
        }
    }
    return 0;
}

static int ovl_readdir(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap,
                       uint32_t *type) {
    Overlay *o = fs->priv;
    if (has_internal_component(path)) {
        return FS_ENOENT;
    }
    FsStat st;
    if (find_layer(o, path, &st) < 0) {
        return FS_ENOENT;
    }
    if (st.type != FS_DIR) {
        return FS_ENOTDIR;
    }
    int contrib[OVL_MAX_LAYERS];
    int nc = 0;
    for (int i = 0; i < o->n; i++) {
        Fs *l = o->layers[i];
        FsStat s2;
        if (l->ops->stat(l, path, &s2) == 0 && s2.type == FS_DIR) {
            contrib[nc++] = i;
        }
        if (blocked_at(l, path, true)) {
            break;
        }
    }
    uint32_t count = 0;
    for (int ci = 0; ci < nc; ci++) {
        Fs *layer = o->layers[contrib[ci]];
        for (uint32_t k = 0;; k++) {
            char nm[FS_NAME_MAX + 1];
            uint32_t ty = 0;
            int r = layer->ops->readdir(layer, path, k, nm, sizeof nm, &ty);
            if (r <= 0) {
                break;
            }
            if (internal_name(nm)) {
                continue;
            }
            bool hidden = false;
            for (int hi = 0; hi < ci && !hidden; hi++) {
                Fs *hl = o->layers[contrib[hi]];
                hidden = child_present(hl, path, nm) || child_whited(hl, path, nm);
            }
            if (hidden) {
                continue;
            }
            if (count == index) {
                if (cap > 0) {
                    strncpy(name, nm, cap);
                    name[cap - 1] = '\0';
                }
                if (type != NULL) {
                    *type = ty;
                }
                return 1;
            }
            count++;
        }
    }
    return 0;
}

static int ovl_unlink(Fs *fs, const char *path) {
    Overlay *o = fs->priv;
    Fs *up = o->layers[0];
    if (has_internal_component(path)) {
        return FS_EINVAL;
    }
    if (strcmp(path, "/") == 0) {
        return FS_EINVAL;
    }
    FsStat st;
    int j = find_layer(o, path, &st);
    if (j < 0) {
        return FS_ENOENT;
    }
    if (st.type == FS_DIR) {
        char nm[FS_NAME_MAX + 1];
        uint32_t ty = 0;
        int more = ovl_readdir(fs, path, 0, nm, sizeof nm, &ty);
        if (more < 0) {
            return more;
        }
        if (more > 0) {
            return FS_ENOTEMPTY;
        }
    }
    bool need_wh = lower_provides(o, path);
    int r;
    if (j == 0) {
        if (st.type == FS_DIR) {
            r = purge_internal(up, path);
            if (r != 0) {
                return r;
            }
        }
        r = up->ops->unlink(up, path);
        if (r != 0) {
            return r;
        }
    }
    if (need_wh) {
        char parent[FS_PATH_MAX];
        char name[FS_NAME_MAX + 1];
        char wh[FS_PATH_MAX];
        r = fs_split(path, parent, sizeof parent, name, sizeof name);
        if (r != 0) {
            return r;
        }
        r = ensure_upper_dir(o, parent);
        if (r != 0) {
            return r;
        }
        if (!wh_path(path, wh, sizeof wh)) {
            return FS_ENAMETOOLONG;
        }
        r = up->ops->create(up, wh, FS_FILE);
        if (r != 0 && r != FS_EEXIST) {
            return r;
        }
    }
    return 0;
}

static void ovl_destroy(Fs *fs) {
    Overlay *o = fs->priv;
    for (int i = 0; i < o->n; i++) {
        fs_put(o->layers[i]);
    }
    kfree(o);
    kfree(fs);
}

static const FsOps overlay_ops = {
    ovl_stat, ovl_read, ovl_write, ovl_create,
    ovl_unlink, ovl_truncate, ovl_readdir, ovl_destroy,
};

Fs *overlay_create(Fs *upper, Fs *const *lowers, int nlowers) {
    if (upper == NULL || nlowers < 0 || nlowers + 1 > OVL_MAX_LAYERS) {
        return NULL;
    }
    Fs *fs = kzalloc(sizeof *fs);
    Overlay *o = kzalloc(sizeof *o);
    if (fs == NULL || o == NULL) {
        kfree(fs);
        kfree(o);
        return NULL;
    }
    o->layers[0] = fs_ref(upper);
    for (int i = 0; i < nlowers; i++) {
        o->layers[i + 1] = fs_ref(lowers[i]);
    }
    o->n = nlowers + 1;
    fs->ops = &overlay_ops;
    fs->kind = "overlay";
    fs->priv = o;
    fs->refs = 1;
    return fs;
}

Fs *overlay_layer(Fs *ovl, int index) {
    if (ovl == NULL || ovl->ops != &overlay_ops) {
        return NULL;
    }
    Overlay *o = ovl->priv;
    return index >= 0 && index < o->n ? o->layers[index] : NULL;
}

int overlay_layer_count(Fs *ovl) {
    if (ovl == NULL || ovl->ops != &overlay_ops) {
        return 0;
    }
    return ((Overlay *)ovl->priv)->n;
}
