#include "fs/ramfs.h"

#include "lib/string.h"
#include "mm/heap.h"

#define FS_MAX_FILE (4u * 1024u * 1024u)

typedef struct RNode {
    char name[FS_NAME_MAX + 1];
    uint32_t type;
    struct RNode *parent;
    struct RNode *child;
    struct RNode *next;
    uint8_t *data;
    uint32_t size;
    uint32_t cap;
} RNode;

typedef struct {
    RNode *root;
    uint32_t used;
    uint32_t limit;
    uint32_t nodes;
} RamFs;

static const FsOps ramfs_ops;

static RNode *node_new(const char *name, size_t len, uint32_t type) {
    RNode *n = kzalloc(sizeof *n);
    if (n == NULL) {
        return NULL;
    }
    memcpy(n->name, name, len);
    n->name[len] = '\0';
    n->type = type;
    return n;
}

static RNode *find_child(RNode *dir, const char *name, size_t len) {
    for (RNode *c = dir->child; c != NULL; c = c->next) {
        if (strlen(c->name) == len && memcmp(c->name, name, len) == 0) {
            return c;
        }
    }
    return NULL;
}

static RNode *lookup(RamFs *r, const char *path) {
    RNode *cur = r->root;
    const char *p = path;
    while (*p == '/') {
        p++;
    }
    while (*p != '\0') {
        const char *end = p;
        while (*end != '\0' && *end != '/') {
            end++;
        }
        if (cur->type != FS_DIR) {
            return NULL;
        }
        cur = find_child(cur, p, (size_t)(end - p));
        if (cur == NULL) {
            return NULL;
        }
        p = end;
        while (*p == '/') {
            p++;
        }
    }
    return cur;
}

static int grow(RamFs *r, RNode *n, uint32_t new_size) {
    if (new_size <= n->size) {
        return 0;
    }
    if (new_size > FS_MAX_FILE) {
        return FS_ENOSPC;
    }
    uint32_t delta = new_size - n->size;
    if (r->limit != 0 && (r->used > r->limit || delta > r->limit - r->used)) {
        return FS_ENOSPC;
    }
    if (new_size > n->cap) {
        uint32_t cap = n->cap * 2u;
        if (cap < new_size) {
            cap = new_size;
        }
        if (cap < 64u) {
            cap = 64u;
        }
        uint8_t *buf = krealloc(n->data, cap);
        if (buf == NULL) {
            return FS_ENOMEM;
        }
        n->data = buf;
        n->cap = cap;
    }
    memset(n->data + n->size, 0, new_size - n->size);
    n->size = new_size;
    r->used += delta;
    return 0;
}

static int ramfs_stat(Fs *fs, const char *path, FsStat *st) {
    RNode *n = lookup(fs->priv, path);
    if (n == NULL) {
        return FS_ENOENT;
    }
    st->type = n->type;
    st->size = n->type == FS_FILE ? n->size : 0;
    return 0;
}

static int ramfs_read(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len) {
    RNode *n = lookup(fs->priv, path);
    if (n == NULL) {
        return FS_ENOENT;
    }
    if (n->type != FS_FILE) {
        return FS_EISDIR;
    }
    if (off >= n->size || len == 0) {
        return 0;
    }
    uint32_t avail = n->size - off;
    uint32_t take = len < avail ? len : avail;
    memcpy(buf, n->data + off, take);
    return (int)take;
}

static int ramfs_write(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len) {
    RamFs *r = fs->priv;
    RNode *n = lookup(r, path);
    if (n == NULL) {
        return FS_ENOENT;
    }
    if (n->type != FS_FILE) {
        return FS_EISDIR;
    }
    if (len == 0) {
        return 0;
    }
    uint64_t end = (uint64_t)off + len;
    if (end > FS_MAX_FILE) {
        return FS_ENOSPC;
    }
    int rc = grow(r, n, (uint32_t)end);
    if (rc != 0) {
        return rc;
    }
    memcpy(n->data + off, buf, len);
    return (int)len;
}

static int ramfs_create_op(Fs *fs, const char *path, uint32_t type) {
    RamFs *r = fs->priv;
    if (type != FS_FILE && type != FS_DIR) {
        return FS_EINVAL;
    }
    char parent[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    int rc = fs_split(path, parent, sizeof parent, name, sizeof name);
    if (rc != 0) {
        return rc;
    }
    RNode *dir = lookup(r, parent);
    if (dir == NULL) {
        return FS_ENOENT;
    }
    if (dir->type != FS_DIR) {
        return FS_ENOTDIR;
    }
    size_t len = strlen(name);
    if (find_child(dir, name, len) != NULL) {
        return FS_EEXIST;
    }
    RNode *n = node_new(name, len, type);
    if (n == NULL) {
        return FS_ENOMEM;
    }
    n->parent = dir;
    RNode **link = &dir->child;
    while (*link != NULL) {
        link = &(*link)->next;
    }
    *link = n;
    r->nodes++;
    return 0;
}

static int ramfs_unlink_op(Fs *fs, const char *path) {
    RamFs *r = fs->priv;
    RNode *n = lookup(r, path);
    if (n == NULL) {
        return FS_ENOENT;
    }
    if (n == r->root) {
        return FS_EINVAL;
    }
    if (n->type == FS_DIR && n->child != NULL) {
        return FS_ENOTEMPTY;
    }
    RNode **link = &n->parent->child;
    while (*link != n) {
        link = &(*link)->next;
    }
    *link = n->next;
    if (n->type == FS_FILE) {
        r->used -= n->size;
    }
    kfree(n->data);
    kfree(n);
    r->nodes--;
    return 0;
}

static int ramfs_truncate_op(Fs *fs, const char *path, uint32_t size) {
    RamFs *r = fs->priv;
    RNode *n = lookup(r, path);
    if (n == NULL) {
        return FS_ENOENT;
    }
    if (n->type != FS_FILE) {
        return FS_EISDIR;
    }
    if (size > n->size) {
        return grow(r, n, size);
    }
    r->used -= n->size - size;
    n->size = size;
    return 0;
}

static int ramfs_readdir_op(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap,
                            uint32_t *type) {
    RNode *d = lookup(fs->priv, path);
    if (d == NULL) {
        return FS_ENOENT;
    }
    if (d->type != FS_DIR) {
        return FS_ENOTDIR;
    }
    RNode *c = d->child;
    while (c != NULL && index > 0) {
        c = c->next;
        index--;
    }
    if (c == NULL) {
        return 0;
    }
    if (cap > 0) {
        strncpy(name, c->name, cap);
        name[cap - 1] = '\0';
    }
    if (type != NULL) {
        *type = c->type;
    }
    return 1;
}

static void free_tree(RNode *n) {
    RNode *c = n->child;
    while (c != NULL) {
        RNode *next = c->next;
        free_tree(c);
        c = next;
    }
    kfree(n->data);
    kfree(n);
}

static void ramfs_destroy(Fs *fs) {
    RamFs *r = fs->priv;
    free_tree(r->root);
    kfree(r);
    kfree(fs);
}

static const FsOps ramfs_ops = {
    ramfs_stat, ramfs_read, ramfs_write, ramfs_create_op,
    ramfs_unlink_op, ramfs_truncate_op, ramfs_readdir_op, ramfs_destroy,
};

Fs *ramfs_create(uint32_t limit) {
    Fs *fs = kzalloc(sizeof *fs);
    RamFs *r = kzalloc(sizeof *r);
    RNode *root = node_new("", 0, FS_DIR);
    if (fs == NULL || r == NULL || root == NULL) {
        kfree(fs);
        kfree(r);
        kfree(root);
        return NULL;
    }
    r->root = root;
    r->limit = limit;
    r->nodes = 1;
    fs->ops = &ramfs_ops;
    fs->kind = "ramfs";
    fs->priv = r;
    fs->refs = 1;
    return fs;
}

void ramfs_set_limit(Fs *fs, uint32_t limit) {
    if (fs->ops == &ramfs_ops) {
        ((RamFs *)fs->priv)->limit = limit;
    }
}

uint32_t ramfs_used(Fs *fs) {
    return fs->ops == &ramfs_ops ? ((RamFs *)fs->priv)->used : 0;
}

uint32_t ramfs_node_count(Fs *fs) {
    return fs->ops == &ramfs_ops ? ((RamFs *)fs->priv)->nodes : 0;
}
