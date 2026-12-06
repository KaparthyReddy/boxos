#include "fs/vfs.h"

#include <stdbool.h>

#include "lib/string.h"
#include "mm/heap.h"

#define REMOVE_MAX_DEPTH 16

Fs *fs_ref(Fs *fs) {
    if (fs != NULL) {
        fs->refs++;
    }
    return fs;
}

void fs_put(Fs *fs) {
    if (fs == NULL) {
        return;
    }
    if (--fs->refs == 0) {
        fs->ops->destroy(fs);
    }
}

const char *fs_strerror(int err) {
    switch (err) {
    case FS_OK:
        return "ok";
    case FS_ENOENT:
        return "no such file or directory";
    case FS_ENOMEM:
        return "out of memory";
    case FS_EEXIST:
        return "already exists";
    case FS_ENOTDIR:
        return "not a directory";
    case FS_EISDIR:
        return "is a directory";
    case FS_EINVAL:
        return "invalid argument";
    case FS_ENOSPC:
        return "no space left";
    case FS_EROFS:
        return "read-only file system";
    case FS_ENAMETOOLONG:
        return "name too long";
    case FS_ENOTEMPTY:
        return "directory not empty";
    default:
        return "unknown error";
    }
}

int fs_normalize(const char *in, char *out, size_t cap) {
    if (in == NULL || in[0] != '/' || cap < 2) {
        return FS_EINVAL;
    }
    size_t outlen = 1;
    out[0] = '/';
    const char *p = in;
    while (*p != '\0') {
        while (*p == '/') {
            p++;
        }
        if (*p == '\0') {
            break;
        }
        const char *end = p;
        while (*end != '\0' && *end != '/') {
            end++;
        }
        size_t clen = (size_t)(end - p);
        if (clen == 1 && p[0] == '.') {
            /* current directory */
        } else if (clen == 2 && p[0] == '.' && p[1] == '.') {
            while (outlen > 1 && out[outlen - 1] != '/') {
                outlen--;
            }
            if (outlen > 1) {
                outlen--;
            }
        } else {
            if (clen > FS_NAME_MAX) {
                return FS_ENAMETOOLONG;
            }
            if (outlen + (outlen > 1 ? 1u : 0u) + clen + 1 > cap) {
                return FS_ENAMETOOLONG;
            }
            if (outlen > 1) {
                out[outlen++] = '/';
            }
            memcpy(out + outlen, p, clen);
            outlen += clen;
        }
        p = end;
    }
    out[outlen] = '\0';
    return 0;
}

int fs_split(const char *path, char *parent, size_t pcap, char *name, size_t ncap) {
    size_t len = strlen(path);
    if (len < 2 || path[0] != '/') {
        return FS_EINVAL;
    }
    size_t idx = len;
    while (idx > 0 && path[idx - 1] != '/') {
        idx--;
    }
    size_t nlen = len - idx;
    if (nlen == 0) {
        return FS_EINVAL;
    }
    if (nlen + 1 > ncap) {
        return FS_ENAMETOOLONG;
    }
    memcpy(name, path + idx, nlen);
    name[nlen] = '\0';
    size_t plen = idx == 1 ? 1 : idx - 1;
    if (plen + 1 > pcap) {
        return FS_ENAMETOOLONG;
    }
    memcpy(parent, path, plen);
    parent[plen] = '\0';
    return 0;
}

int fs_join(const char *parent, const char *name, char *out, size_t cap) {
    size_t plen = strlen(parent);
    size_t nlen = strlen(name);
    bool root = plen == 1 && parent[0] == '/';
    size_t total = (root ? 0 : plen) + 1 + nlen;
    if (total + 1 > cap) {
        return FS_ENAMETOOLONG;
    }
    size_t pos = 0;
    if (!root) {
        memcpy(out, parent, plen);
        pos = plen;
    }
    out[pos++] = '/';
    memcpy(out + pos, name, nlen);
    out[pos + nlen] = '\0';
    return 0;
}

int vfs_stat(Fs *fs, const char *path, FsStat *st) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->stat(fs, norm, st);
}

int vfs_read(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->read(fs, norm, off, buf, len);
}

int vfs_write(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->write(fs, norm, off, buf, len);
}

int vfs_create(Fs *fs, const char *path) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->create(fs, norm, FS_FILE);
}

int vfs_mkdir(Fs *fs, const char *path) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->create(fs, norm, FS_DIR);
}

int vfs_unlink(Fs *fs, const char *path) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->unlink(fs, norm);
}

int vfs_truncate(Fs *fs, const char *path, uint32_t size) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->truncate(fs, norm, size);
}

int vfs_readdir(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap, uint32_t *type) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    return r != 0 ? r : fs->ops->readdir(fs, norm, index, name, cap, type);
}

int vfs_read_all(Fs *fs, const char *path, uint8_t **data, uint32_t *size) {
    FsStat st;
    int r = vfs_stat(fs, path, &st);
    if (r != 0) {
        return r;
    }
    if (st.type != FS_FILE) {
        return FS_EISDIR;
    }
    uint8_t *buf = kmalloc((size_t)st.size + 1u);
    if (buf == NULL) {
        return FS_ENOMEM;
    }
    uint32_t off = 0;
    while (off < st.size) {
        int n = vfs_read(fs, path, off, buf + off, st.size - off);
        if (n <= 0) {
            kfree(buf);
            return n < 0 ? n : FS_EINVAL;
        }
        off += (uint32_t)n;
    }
    buf[st.size] = '\0';
    *data = buf;
    *size = st.size;
    return 0;
}

int vfs_write_file(Fs *fs, const char *path, const void *data, uint32_t size) {
    FsStat st;
    int r = vfs_stat(fs, path, &st);
    if (r == FS_ENOENT) {
        r = vfs_create(fs, path);
        if (r != 0) {
            return r;
        }
    } else if (r != 0) {
        return r;
    } else if (st.type != FS_FILE) {
        return FS_EISDIR;
    } else {
        r = vfs_truncate(fs, path, 0);
        if (r != 0) {
            return r;
        }
    }
    if (size == 0) {
        return 0;
    }
    int w = vfs_write(fs, path, 0, data, size);
    if (w < 0) {
        return w;
    }
    return (uint32_t)w == size ? 0 : FS_ENOSPC;
}

int vfs_mkdirs(Fs *fs, const char *path) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    if (r != 0) {
        return r;
    }
    size_t len = strlen(norm);
    if (len <= 1) {
        return 0;
    }
    char prefix[FS_PATH_MAX];
    for (size_t i = 1; i <= len; i++) {
        if (norm[i] != '/' && norm[i] != '\0') {
            continue;
        }
        memcpy(prefix, norm, i);
        prefix[i] = '\0';
        FsStat st;
        r = fs->ops->stat(fs, prefix, &st);
        if (r == 0) {
            if (st.type != FS_DIR) {
                return FS_ENOTDIR;
            }
            continue;
        }
        r = fs->ops->create(fs, prefix, FS_DIR);
        if (r != 0) {
            return r;
        }
    }
    return 0;
}

static int remove_rec(Fs *fs, const char *path, int depth) {
    if (depth > REMOVE_MAX_DEPTH) {
        return FS_ENAMETOOLONG;
    }
    FsStat st;
    int r = fs->ops->stat(fs, path, &st);
    if (r != 0) {
        return r;
    }
    if (st.type == FS_DIR) {
        for (;;) {
            char name[FS_NAME_MAX + 1];
            uint32_t type = 0;
            int more = fs->ops->readdir(fs, path, 0, name, sizeof name, &type);
            if (more < 0) {
                return more;
            }
            if (more == 0) {
                break;
            }
            char child[FS_PATH_MAX];
            r = fs_join(path, name, child, sizeof child);
            if (r != 0) {
                return r;
            }
            r = remove_rec(fs, child, depth + 1);
            if (r != 0) {
                return r;
            }
        }
    }
    return fs->ops->unlink(fs, path);
}

int vfs_remove_all(Fs *fs, const char *path) {
    char norm[FS_PATH_MAX];
    int r = fs_normalize(path, norm, sizeof norm);
    if (r != 0) {
        return r;
    }
    if (strcmp(norm, "/") == 0) {
        return FS_EINVAL;
    }
    return remove_rec(fs, norm, 0);
}

int vfs_dir_count(Fs *fs, const char *path) {
    int count = 0;
    for (;;) {
        char name[FS_NAME_MAX + 1];
        uint32_t type = 0;
        int r = vfs_readdir(fs, path, (uint32_t)count, name, sizeof name, &type);
        if (r < 0) {
            return r;
        }
        if (r == 0) {
            return count;
        }
        count++;
    }
}
