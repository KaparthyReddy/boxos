#ifndef BOXOS_FS_VFS_H
#define BOXOS_FS_VFS_H

#include <stddef.h>
#include <stdint.h>

#define FS_PATH_MAX 256
#define FS_NAME_MAX 31

#define FS_FILE 1
#define FS_DIR 2

#define FS_OK 0
#define FS_ENOENT (-2)
#define FS_ENOMEM (-12)
#define FS_EEXIST (-17)
#define FS_ENOTDIR (-20)
#define FS_EISDIR (-21)
#define FS_EINVAL (-22)
#define FS_ENOSPC (-28)
#define FS_EROFS (-30)
#define FS_ENAMETOOLONG (-36)
#define FS_ENOTEMPTY (-39)

typedef struct FsStat {
    uint32_t type;
    uint32_t size;
} FsStat;

typedef struct Fs Fs;

typedef struct FsOps {
    int (*stat)(Fs *fs, const char *path, FsStat *st);
    int (*read)(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len);
    int (*write)(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len);
    int (*create)(Fs *fs, const char *path, uint32_t type);
    int (*unlink)(Fs *fs, const char *path);
    int (*truncate)(Fs *fs, const char *path, uint32_t size);
    int (*readdir)(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap,
                   uint32_t *type);
    void (*destroy)(Fs *fs);
} FsOps;

struct Fs {
    const FsOps *ops;
    const char *kind;
    void *priv;
    int refs;
};

Fs *fs_ref(Fs *fs);
void fs_put(Fs *fs);
const char *fs_strerror(int err);

int fs_normalize(const char *in, char *out, size_t cap);
int fs_split(const char *path, char *parent, size_t pcap, char *name, size_t ncap);
int fs_join(const char *parent, const char *name, char *out, size_t cap);

int vfs_stat(Fs *fs, const char *path, FsStat *st);
int vfs_read(Fs *fs, const char *path, uint32_t off, void *buf, uint32_t len);
int vfs_write(Fs *fs, const char *path, uint32_t off, const void *buf, uint32_t len);
int vfs_create(Fs *fs, const char *path);
int vfs_mkdir(Fs *fs, const char *path);
int vfs_unlink(Fs *fs, const char *path);
int vfs_truncate(Fs *fs, const char *path, uint32_t size);
int vfs_readdir(Fs *fs, const char *path, uint32_t index, char *name, uint32_t cap, uint32_t *type);

int vfs_read_all(Fs *fs, const char *path, uint8_t **data, uint32_t *size);
int vfs_write_file(Fs *fs, const char *path, const void *data, uint32_t size);
int vfs_mkdirs(Fs *fs, const char *path);
int vfs_remove_all(Fs *fs, const char *path);
int vfs_dir_count(Fs *fs, const char *path);

#endif
