#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "fs/image.h"
#include "fs/images.h"
#include "fs/overlay.h"
#include "fs/ramfs.h"
#include "fs/vfs.h"
#include "lib/crc32.h"
#include "lib/endian.h"
#include "mm/heap.h"
#include "proc/progs.h"
#include "test/check.h"

static uint32_t heap_used_bytes(void) {
    HeapStats s;
    heap_stats(&s);
    return s.used;
}

static int slurp(Fs *fs, const char *path, char *out, uint32_t cap) {
    FsStat st;
    int r = vfs_stat(fs, path, &st);
    if (r < 0) {
        return r;
    }
    if (st.type != FS_FILE) {
        return FS_EISDIR;
    }
    uint32_t n = st.size < cap - 1 ? st.size : cap - 1;
    int got = vfs_read(fs, path, 0, out, n);
    if (got < 0) {
        return got;
    }
    out[got] = '\0';
    return got;
}

#define CHECK_FILE(fs, path, expected)                      \
    do {                                                    \
        char b_[256];                                       \
        int r_ = slurp((fs), (path), b_, sizeof b_);        \
        CHECK(r_ >= 0);                                     \
        if (r_ >= 0) {                                      \
            CHECK_STR(b_, (expected));                      \
        }                                                   \
    } while (0)

static bool has_entry(Fs *fs, const char *dir, const char *name) {
    for (uint32_t i = 0;; i++) {
        char nm[FS_NAME_MAX + 1];
        uint32_t ty = 0;
        int r = vfs_readdir(fs, dir, i, nm, sizeof nm, &ty);
        if (r <= 0) {
            return false;
        }
        if (strcmp(nm, name) == 0) {
            return true;
        }
    }
}

static Fs *open_image(const char *name) {
    const BuiltinImage *im = image_find(name);
    if (im == NULL) {
        return NULL;
    }
    int err = 0;
    return imagefs_open(im->start, (uint32_t)(im->end - im->start), &err);
}

void test_crc32(void) {
    CHECK(crc32("123456789", 9) == 0xCBF43926u);
    CHECK(crc32("", 0) == 0u);
    CHECK(crc32("a", 1) == 0xE8B7BE43u);
}

void test_fs_path(void) {
    char out[FS_PATH_MAX];
    CHECK_INT(fs_normalize("/", out, sizeof out), 0);
    CHECK_STR(out, "/");
    CHECK_INT(fs_normalize("/a/b", out, sizeof out), 0);
    CHECK_STR(out, "/a/b");
    CHECK_INT(fs_normalize("//a///b/", out, sizeof out), 0);
    CHECK_STR(out, "/a/b");
    CHECK_INT(fs_normalize("/a/./b/../c", out, sizeof out), 0);
    CHECK_STR(out, "/a/c");
    CHECK_INT(fs_normalize("/..", out, sizeof out), 0);
    CHECK_STR(out, "/");
    CHECK_INT(fs_normalize("/a/../..", out, sizeof out), 0);
    CHECK_STR(out, "/");
    CHECK_INT(fs_normalize("/a/b/..", out, sizeof out), 0);
    CHECK_STR(out, "/a");
    CHECK_INT(fs_normalize("/./", out, sizeof out), 0);
    CHECK_STR(out, "/");
    CHECK_INT(fs_normalize("relative", out, sizeof out), FS_EINVAL);
    CHECK_INT(fs_normalize("", out, sizeof out), FS_EINVAL);
    CHECK_INT(fs_normalize(NULL, out, sizeof out), FS_EINVAL);

    char longc[64];
    longc[0] = '/';
    for (int i = 0; i < 32; i++) {
        longc[1 + i] = 'x';
    }
    longc[33] = '\0';
    CHECK_INT(fs_normalize(longc, out, sizeof out), FS_ENAMETOOLONG);
    longc[32] = '\0';
    CHECK_INT(fs_normalize(longc, out, sizeof out), 0);

    char many[400];
    size_t pos = 0;
    for (int c = 0; c < 15; c++) {
        many[pos++] = '/';
        for (int i = 0; i < 20; i++) {
            many[pos++] = 'a';
        }
    }
    many[pos] = '\0';
    CHECK_INT(fs_normalize(many, out, sizeof out), FS_ENAMETOOLONG);

    char parent[FS_PATH_MAX];
    char name[FS_NAME_MAX + 1];
    CHECK_INT(fs_split("/a/b", parent, sizeof parent, name, sizeof name), 0);
    CHECK_STR(parent, "/a");
    CHECK_STR(name, "b");
    CHECK_INT(fs_split("/x", parent, sizeof parent, name, sizeof name), 0);
    CHECK_STR(parent, "/");
    CHECK_STR(name, "x");
    CHECK_INT(fs_split("/", parent, sizeof parent, name, sizeof name), FS_EINVAL);

    CHECK_INT(fs_join("/", "x", out, sizeof out), 0);
    CHECK_STR(out, "/x");
    CHECK_INT(fs_join("/a", "b", out, sizeof out), 0);
    CHECK_STR(out, "/a/b");
}

void test_ramfs(void) {
    uint32_t base = heap_used_bytes();
    Fs *fs = ramfs_create(0);
    CHECK(fs != NULL);
    if (fs == NULL) {
        return;
    }
    CHECK_INT(ramfs_node_count(fs), 1);
    CHECK_INT(vfs_mkdir(fs, "/a"), 0);
    CHECK_INT(vfs_mkdir(fs, "/a"), FS_EEXIST);
    CHECK_INT(vfs_create(fs, "/a/f"), 0);
    CHECK_INT(vfs_create(fs, "/a/f"), FS_EEXIST);
    CHECK_INT(vfs_create(fs, "/x/y"), FS_ENOENT);
    CHECK_INT(vfs_create(fs, "/a/f/z"), FS_ENOTDIR);
    CHECK_INT(vfs_create(fs, "/this_name_is_far_too_long_for_the_fs"), FS_ENAMETOOLONG);

    CHECK_INT(vfs_write(fs, "/a/f", 0, "hello", 5), 5);
    CHECK_FILE(fs, "/a/f", "hello");
    char buf[16];
    CHECK_INT(vfs_read(fs, "/a/f", 2, buf, 10), 3);
    CHECK(memcmp(buf, "llo", 3) == 0);
    CHECK_INT(vfs_read(fs, "/a/f", 5, buf, 10), 0);
    CHECK_INT(vfs_read(fs, "/a/f", 100, buf, 10), 0);

    CHECK_INT(vfs_write(fs, "/a/f", 8, "X", 1), 1);
    FsStat st;
    CHECK_INT(vfs_stat(fs, "/a/f", &st), 0);
    CHECK_INT(st.type, FS_FILE);
    CHECK_INT(st.size, 9);
    CHECK_INT(vfs_read(fs, "/a/f", 0, buf, 9), 9);
    CHECK(memcmp(buf, "hello\0\0\0X", 9) == 0);

    CHECK_INT(vfs_truncate(fs, "/a/f", 3), 0);
    CHECK_FILE(fs, "/a/f", "hel");
    CHECK_INT(vfs_truncate(fs, "/a/f", 6), 0);
    CHECK_INT(vfs_read(fs, "/a/f", 0, buf, 6), 6);
    CHECK(memcmp(buf, "hel\0\0\0", 6) == 0);
    CHECK_INT(vfs_truncate(fs, "/a", 0), FS_EISDIR);
    CHECK_INT(vfs_write(fs, "/a", 0, "x", 1), FS_EISDIR);
    CHECK_INT(vfs_read(fs, "/a", 0, buf, 1), FS_EISDIR);
    CHECK_INT(vfs_write(fs, "/missing", 0, "x", 1), FS_ENOENT);

    CHECK_INT(vfs_stat(fs, "/", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_stat(fs, "/a", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_stat(fs, "/nope", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(fs, "/a/../a/./f", &st), 0);

    CHECK_INT(vfs_create(fs, "/a/b"), 0);
    CHECK_INT(vfs_create(fs, "/a/c"), 0);
    char nm[FS_NAME_MAX + 1];
    uint32_t ty = 0;
    CHECK_INT(vfs_readdir(fs, "/a", 0, nm, sizeof nm, &ty), 1);
    CHECK_STR(nm, "f");
    CHECK_INT(ty, FS_FILE);
    CHECK_INT(vfs_readdir(fs, "/a", 1, nm, sizeof nm, &ty), 1);
    CHECK_STR(nm, "b");
    CHECK_INT(vfs_readdir(fs, "/a", 2, nm, sizeof nm, &ty), 1);
    CHECK_STR(nm, "c");
    CHECK_INT(vfs_readdir(fs, "/a", 3, nm, sizeof nm, &ty), 0);
    CHECK_INT(vfs_readdir(fs, "/a/f", 0, nm, sizeof nm, &ty), FS_ENOTDIR);
    CHECK_INT(vfs_readdir(fs, "/zz", 0, nm, sizeof nm, &ty), FS_ENOENT);
    CHECK_INT(vfs_dir_count(fs, "/a"), 3);

    CHECK_INT(vfs_unlink(fs, "/a"), FS_ENOTEMPTY);
    CHECK_INT(vfs_unlink(fs, "/a/b"), 0);
    CHECK_INT(vfs_unlink(fs, "/a/b"), FS_ENOENT);
    CHECK_INT(vfs_unlink(fs, "/"), FS_EINVAL);

    uint32_t used_before = ramfs_used(fs);
    CHECK_INT(vfs_create(fs, "/big"), 0);
    uint8_t *chunk = kmalloc(1000);
    CHECK(chunk != NULL);
    if (chunk != NULL) {
        bool ok = true;
        for (uint32_t i = 0; i < 100; i++) {
            for (uint32_t j = 0; j < 1000; j++) {
                chunk[j] = (uint8_t)(i + j);
            }
            ok = ok && vfs_write(fs, "/big", i * 1000u, chunk, 1000) == 1000;
        }
        CHECK(ok);
        CHECK_INT(ramfs_used(fs), used_before + 100000);
        ok = true;
        for (uint32_t i = 0; i < 100; i++) {
            int n = vfs_read(fs, "/big", i * 1000u, chunk, 1000);
            ok = ok && n == 1000;
            for (uint32_t j = 0; j < 1000 && ok; j++) {
                if (chunk[j] != (uint8_t)(i + j)) {
                    ok = false;
                }
            }
        }
        CHECK(ok);
        kfree(chunk);
    }
    CHECK_INT(vfs_unlink(fs, "/big"), 0);
    CHECK_INT(ramfs_used(fs), used_before);

    uint8_t *data = NULL;
    uint32_t size = 0;
    CHECK_INT(vfs_write_file(fs, "/note.txt", "first version", 13), 0);
    CHECK_INT(vfs_write_file(fs, "/note.txt", "second", 6), 0);
    CHECK_INT(vfs_read_all(fs, "/note.txt", &data, &size), 0);
    CHECK_INT(size, 6);
    CHECK(data != NULL && memcmp(data, "second", 6) == 0 && data[6] == '\0');
    kfree(data);
    CHECK_INT(vfs_write_file(fs, "/a", "x", 1), FS_EISDIR);
    CHECK_INT(vfs_read_all(fs, "/a", &data, &size), FS_EISDIR);

    CHECK_INT(vfs_mkdirs(fs, "/p/q/r"), 0);
    CHECK_INT(vfs_stat(fs, "/p/q/r", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_mkdirs(fs, "/p/q/r"), 0);
    CHECK_INT(vfs_mkdirs(fs, "/note.txt/x"), FS_ENOTDIR);
    CHECK_INT(vfs_write_file(fs, "/p/q/r/leaf", "z", 1), 0);
    CHECK_INT(vfs_remove_all(fs, "/p"), 0);
    CHECK_INT(vfs_stat(fs, "/p", &st), FS_ENOENT);
    CHECK_INT(vfs_remove_all(fs, "/"), FS_EINVAL);

    fs_put(fs);
    CHECK_INT(heap_used_bytes(), base);
}

void test_ramfs_limit(void) {
    Fs *fs = ramfs_create(100);
    CHECK(fs != NULL);
    if (fs == NULL) {
        return;
    }
    uint8_t blob[128];
    memset(blob, 'q', sizeof blob);
    CHECK_INT(vfs_create(fs, "/one"), 0);
    CHECK_INT(vfs_create(fs, "/two"), 0);
    CHECK_INT(vfs_write(fs, "/one", 0, blob, 60), 60);
    CHECK_INT(ramfs_used(fs), 60);
    CHECK_INT(vfs_write(fs, "/two", 0, blob, 50), FS_ENOSPC);
    CHECK_INT(ramfs_used(fs), 60);
    CHECK_INT(vfs_write(fs, "/two", 0, blob, 40), 40);
    CHECK_INT(ramfs_used(fs), 100);
    CHECK_INT(vfs_truncate(fs, "/two", 41), FS_ENOSPC);
    CHECK_INT(vfs_write(fs, "/one", 60, blob, 1), FS_ENOSPC);
    CHECK_INT(vfs_unlink(fs, "/one"), 0);
    CHECK_INT(ramfs_used(fs), 40);
    CHECK_INT(vfs_write(fs, "/two", 0, blob, 100), 100);
    CHECK_INT(vfs_write(fs, "/two", 0, blob, 101), FS_ENOSPC);
    ramfs_set_limit(fs, 0);
    CHECK_INT(vfs_write(fs, "/two", 0, blob, 101), 101);
    fs_put(fs);
}

static void fix_crc(uint8_t *blob, uint32_t len) {
    wr32(blob + 12, crc32(blob + IMAGE_HEADER_SIZE, len - IMAGE_HEADER_SIZE));
}

void test_image_validate(void) {
    CHECK(image_count() >= 2);
    const BuiltinImage *im = image_find("base");
    CHECK(im != NULL);
    if (im == NULL) {
        return;
    }
    uint32_t len = (uint32_t)(im->end - im->start);
    uint32_t count = 0;
    CHECK_INT(image_validate(im->start, len, &count), IMG_OK);
    CHECK_INT(count, 9 + prog_count());

    uint8_t *copy = kmalloc(len);
    CHECK(copy != NULL);
    if (copy == NULL) {
        return;
    }
    memcpy(copy, im->start, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_OK);

    copy[0] ^= 1;
    CHECK_INT(image_validate(copy, len, NULL), IMG_EMAGIC);
    copy[0] ^= 1;
    CHECK_INT(image_validate(copy, len - 1, NULL), IMG_ESIZE);
    CHECK_INT(image_validate(copy, 20, NULL), IMG_ETOOSHORT);
    copy[len - 1] ^= 0x55;
    CHECK_INT(image_validate(copy, len, NULL), IMG_ECRC);
    copy[len - 1] ^= 0x55;

    uint32_t saved = rd32(copy + 4);
    wr32(copy + 4, 0);
    CHECK_INT(image_validate(copy, len, NULL), IMG_ECOUNT);
    wr32(copy + 4, 5000);
    CHECK_INT(image_validate(copy, len, NULL), IMG_ECOUNT);
    wr32(copy + 4, saved);
    CHECK_INT(image_validate(copy, len, NULL), IMG_OK);

    uint8_t *e1 = copy + IMAGE_HEADER_SIZE + IMAGE_ENTRY_SIZE;
    uint8_t keep[IMAGE_ENTRY_SIZE];
    memcpy(keep, e1, sizeof keep);

    wr32(e1, 5);
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_EPARENT);
    memcpy(e1, keep, sizeof keep);

    e1[4] = 7;
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_ETYPE);
    memcpy(e1, keep, sizeof keep);

    e1[5] = 28;
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_ENAME);
    memcpy(e1, keep, sizeof keep);

    e1[16] = '/';
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_ENAME);
    memcpy(e1, keep, sizeof keep);

    uint8_t *file_entry = copy + IMAGE_HEADER_SIZE + 2u * IMAGE_ENTRY_SIZE;
    uint8_t keep_file[IMAGE_ENTRY_SIZE];
    memcpy(keep_file, file_entry, sizeof keep_file);
    wr32(file_entry + 8, len);
    wr32(file_entry + 12, 64);
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_EDATA);
    memcpy(file_entry, keep_file, sizeof keep_file);

    uint8_t *etc_entry = copy + IMAGE_HEADER_SIZE + (2u + prog_count()) * IMAGE_ENTRY_SIZE;
    uint8_t keep_etc[IMAGE_ENTRY_SIZE];
    memcpy(keep_etc, etc_entry, sizeof keep_etc);
    memcpy(etc_entry + 16, e1 + 16, 32);
    etc_entry[5] = e1[5];
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_EDUP);
    memcpy(etc_entry, keep_etc, sizeof keep_etc);

    uint8_t *root = copy + IMAGE_HEADER_SIZE;
    uint8_t keep_root[IMAGE_ENTRY_SIZE];
    memcpy(keep_root, root, sizeof keep_root);
    wr32(root, 3);
    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_EROOT);
    memcpy(root, keep_root, sizeof keep_root);

    fix_crc(copy, len);
    CHECK_INT(image_validate(copy, len, NULL), IMG_OK);
    kfree(copy);

    int err = 0;
    CHECK(imagefs_open(im->start, len - 1, &err) == NULL);
    CHECK_INT(err, IMG_ESIZE);
}

void test_imagefs(void) {
    Fs *fs = open_image("base");
    CHECK(fs != NULL);
    if (fs == NULL) {
        return;
    }
    CHECK_FILE(fs, "/etc/motd", "welcome to boxos\n");
    CHECK_FILE(fs, "/etc/hostname", "boxos\n");
    CHECK_FILE(fs, "/etc/os-release", "NAME=boxos\nVERSION=0.1\n");
    CHECK_FILE(fs, "/greeting.txt", "hello from the base image\n");
    CHECK_FILE(fs, "/etc/../etc//motd", "welcome to boxos\n");

    FsStat st;
    CHECK_INT(vfs_stat(fs, "/etc", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_stat(fs, "/home", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_stat(fs, "/nope", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(fs, "/etc/motd/x", &st), FS_ENOENT);

    char nm[FS_NAME_MAX + 1];
    uint32_t ty = 0;
    const char *root_names[] = {"bin", "etc", "greeting.txt", "home", "tmp"};
    for (uint32_t i = 0; i < 5; i++) {
        CHECK_INT(vfs_readdir(fs, "/", i, nm, sizeof nm, &ty), 1);
        CHECK_STR(nm, root_names[i]);
    }
    CHECK_INT(vfs_readdir(fs, "/", 5, nm, sizeof nm, &ty), 0);
    CHECK_INT(vfs_dir_count(fs, "/etc"), 3);
    CHECK_INT(vfs_dir_count(fs, "/home"), 0);
    CHECK_INT(vfs_dir_count(fs, "/bin"), (int)prog_count());
    CHECK_INT(vfs_readdir(fs, "/etc/motd", 0, nm, sizeof nm, &ty), FS_ENOTDIR);

    const Program *hello = prog_find("hello");
    CHECK(hello != NULL);
    if (hello != NULL) {
        uint32_t hello_size = (uint32_t)(hello->end - hello->start);
        uint8_t *data = NULL;
        uint32_t size = 0;
        CHECK_INT(vfs_read_all(fs, "/bin/hello", &data, &size), 0);
        CHECK_INT(size, hello_size);
        CHECK(data != NULL && memcmp(data, hello->start, hello_size) == 0);
        kfree(data);
    }

    CHECK_INT(vfs_write(fs, "/etc/motd", 0, "x", 1), FS_EROFS);
    CHECK_INT(vfs_create(fs, "/new"), FS_EROFS);
    CHECK_INT(vfs_mkdir(fs, "/newdir"), FS_EROFS);
    CHECK_INT(vfs_unlink(fs, "/etc/motd"), FS_EROFS);
    CHECK_INT(vfs_truncate(fs, "/etc/motd", 0), FS_EROFS);
    fs_put(fs);

    Fs *tiny = open_image("tiny");
    CHECK(tiny != NULL);
    if (tiny != NULL) {
        CHECK_FILE(tiny, "/etc/motd", "tiny image\n");
        CHECK_FILE(tiny, "/tiny.txt", "tiny\n");
        CHECK_INT(vfs_dir_count(tiny, "/"), 2);
        fs_put(tiny);
    }
}

static Fs *overlay_over(Fs *upper, Fs *lower) {
    Fs *lowers[1] = {lower};
    Fs *ovl = overlay_create(upper, lowers, 1);
    fs_put(upper);
    fs_put(lower);
    return ovl;
}

void test_overlay_basic(void) {
    uint32_t base = heap_used_bytes();
    Fs *ovl = overlay_over(ramfs_create(0), open_image("base"));
    CHECK(ovl != NULL);
    if (ovl == NULL) {
        return;
    }
    Fs *upper = overlay_layer(ovl, 0);
    Fs *lower = overlay_layer(ovl, 1);
    CHECK_INT(overlay_layer_count(ovl), 2);

    CHECK_FILE(ovl, "/etc/motd", "welcome to boxos\n");
    FsStat st;
    CHECK_INT(vfs_stat(ovl, "/nope", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(upper, "/etc/motd", &st), FS_ENOENT);

    CHECK_INT(vfs_write(ovl, "/etc/motd", 0, "WELCOME", 7), 7);
    CHECK_FILE(ovl, "/etc/motd", "WELCOME to boxos\n");
    CHECK_FILE(lower, "/etc/motd", "welcome to boxos\n");
    CHECK_INT(vfs_stat(upper, "/etc/motd", &st), 0);
    CHECK_INT(vfs_stat(upper, "/etc", &st), 0);
    CHECK_INT(st.type, FS_DIR);

    CHECK_INT(vfs_create(ovl, "/etc/new.conf"), 0);
    CHECK_INT(vfs_write(ovl, "/etc/new.conf", 0, "a=1\n", 4), 4);
    CHECK_FILE(ovl, "/etc/new.conf", "a=1\n");
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 4);
    CHECK(has_entry(ovl, "/etc", "motd"));
    CHECK(has_entry(ovl, "/etc", "new.conf"));
    CHECK(has_entry(ovl, "/etc", "hostname"));
    CHECK(has_entry(ovl, "/etc", "os-release"));
    CHECK(!has_entry(ovl, "/etc", ".wh..opq"));

    CHECK_INT(vfs_create(ovl, "/etc/motd"), FS_EEXIST);
    CHECK_INT(vfs_mkdir(ovl, "/etc"), FS_EEXIST);
    CHECK_INT(vfs_create(ovl, "/nodir/x"), FS_ENOENT);
    CHECK_INT(vfs_create(ovl, "/etc/motd/x"), FS_ENOTDIR);
    CHECK_INT(vfs_write(ovl, "/etc", 0, "x", 1), FS_EISDIR);
    CHECK_INT(vfs_write(ovl, "/missing", 0, "x", 1), FS_ENOENT);

    CHECK_INT(vfs_mkdir(ovl, "/data"), 0);
    CHECK_INT(vfs_write_file(ovl, "/data/a.txt", "alpha", 5), 0);
    CHECK_FILE(ovl, "/data/a.txt", "alpha");
    CHECK_INT(vfs_stat(ovl, "/data", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_stat(lower, "/data", &st), FS_ENOENT);

    CHECK_INT(vfs_create(ovl, "/.wh.x"), FS_EINVAL);
    CHECK_INT(vfs_mkdir(ovl, "/etc/.wh..opq"), FS_EINVAL);
    CHECK_INT(vfs_stat(ovl, "/etc/.wh..opq", &st), FS_ENOENT);
    CHECK_INT(vfs_create(ovl, "/abcdefghijklmnopqrstuvwxyzab"), FS_ENAMETOOLONG);
    CHECK_INT(vfs_create(ovl, "/abcdefghijklmnopqrstuvwxyza"), 0);

    CHECK_INT(vfs_truncate(ovl, "/greeting.txt", 5), 0);
    CHECK_FILE(ovl, "/greeting.txt", "hello");
    CHECK_FILE(lower, "/greeting.txt", "hello from the base image\n");
    CHECK_INT(vfs_truncate(ovl, "/etc", 0), FS_EISDIR);

    fs_put(ovl);
    CHECK_INT(heap_used_bytes(), base);
}

void test_overlay_delete(void) {
    uint32_t base = heap_used_bytes();
    Fs *ovl = overlay_over(ramfs_create(0), open_image("base"));
    CHECK(ovl != NULL);
    if (ovl == NULL) {
        return;
    }
    Fs *upper = overlay_layer(ovl, 0);
    Fs *lower = overlay_layer(ovl, 1);
    FsStat st;

    CHECK_INT(vfs_unlink(ovl, "/etc/hostname"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc/hostname", &st), FS_ENOENT);
    CHECK(!has_entry(ovl, "/etc", "hostname"));
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 2);
    CHECK_INT(vfs_stat(upper, "/etc/.wh.hostname", &st), 0);
    CHECK_FILE(lower, "/etc/hostname", "boxos\n");

    CHECK_INT(vfs_create(ovl, "/etc/hostname"), 0);
    CHECK_INT(vfs_stat(upper, "/etc/.wh.hostname", &st), FS_ENOENT);
    CHECK_INT(vfs_write(ovl, "/etc/hostname", 0, "box2\n", 5), 5);
    CHECK_FILE(ovl, "/etc/hostname", "box2\n");
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 3);

    CHECK_INT(vfs_unlink(ovl, "/etc"), FS_ENOTEMPTY);
    CHECK_INT(vfs_unlink(ovl, "/etc/motd"), 0);
    CHECK_INT(vfs_unlink(ovl, "/etc/hostname"), 0);
    CHECK_INT(vfs_unlink(ovl, "/etc/os-release"), 0);
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 0);
    CHECK_INT(vfs_unlink(ovl, "/etc"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(ovl, "/etc/motd", &st), FS_ENOENT);
    CHECK(!has_entry(ovl, "/", "etc"));
    CHECK_INT(vfs_unlink(ovl, "/etc"), FS_ENOENT);

    CHECK_INT(vfs_mkdir(ovl, "/etc"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc", &st), 0);
    CHECK_INT(st.type, FS_DIR);
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc/motd", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(upper, "/etc/.wh..opq", &st), 0);
    CHECK_INT(vfs_write_file(ovl, "/etc/fresh", "new", 3), 0);
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 1);
    CHECK_FILE(ovl, "/etc/fresh", "new");

    CHECK_INT(vfs_unlink(ovl, "/etc/fresh"), 0);
    CHECK_INT(vfs_unlink(ovl, "/etc"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc", &st), FS_ENOENT);
    CHECK_INT(vfs_stat(ovl, "/etc/motd", &st), FS_ENOENT);

    CHECK_INT(vfs_unlink(ovl, "/"), FS_EINVAL);
    CHECK_INT(vfs_unlink(ovl, "/nothing"), FS_ENOENT);
    CHECK_INT(vfs_unlink(ovl, "/.wh.etc"), FS_EINVAL);

    CHECK_INT(vfs_remove_all(ovl, "/bin"), 0);
    CHECK_INT(vfs_stat(ovl, "/bin", &st), FS_ENOENT);
    CHECK(!has_entry(ovl, "/", "bin"));
    CHECK(has_entry(ovl, "/", "greeting.txt"));

    CHECK_INT(vfs_mkdir(ovl, "/scratch"), 0);
    CHECK_INT(vfs_write_file(ovl, "/scratch/f", "1", 1), 0);
    CHECK_INT(vfs_unlink(ovl, "/scratch/f"), 0);
    CHECK_INT(vfs_unlink(ovl, "/scratch"), 0);
    CHECK_INT(vfs_stat(upper, "/.wh.scratch", &st), FS_ENOENT);

    fs_put(ovl);
    CHECK_INT(heap_used_bytes(), base);
}

void test_overlay_layers(void) {
    uint32_t base = heap_used_bytes();
    Fs *lowers[2] = {open_image("tiny"), open_image("base")};
    Fs *upper = ramfs_create(0);
    Fs *ovl = overlay_create(upper, lowers, 2);
    fs_put(upper);
    fs_put(lowers[0]);
    fs_put(lowers[1]);
    CHECK(ovl != NULL);
    if (ovl == NULL) {
        return;
    }
    CHECK_INT(overlay_layer_count(ovl), 3);
    CHECK_FILE(ovl, "/etc/motd", "tiny image\n");
    CHECK_FILE(ovl, "/etc/hostname", "boxos\n");
    CHECK_FILE(ovl, "/tiny.txt", "tiny\n");
    CHECK_FILE(ovl, "/greeting.txt", "hello from the base image\n");
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 3);
    CHECK_INT(vfs_dir_count(ovl, "/"), 6);

    FsStat st;
    CHECK_INT(vfs_unlink(ovl, "/etc/motd"), 0);
    CHECK_INT(vfs_stat(ovl, "/etc/motd", &st), FS_ENOENT);
    CHECK_INT(vfs_dir_count(ovl, "/etc"), 2);

    Fs *layer1 = fs_ref(overlay_layer(ovl, 0));
    Fs *layer2 = fs_ref(overlay_layer(ovl, 1));
    Fs *layer3 = fs_ref(overlay_layer(ovl, 2));
    Fs *stack[3] = {layer1, layer2, layer3};
    Fs *new_upper = ramfs_create(0);
    Fs *ovl2 = overlay_create(new_upper, stack, 3);
    fs_put(new_upper);
    fs_put(layer1);
    fs_put(layer2);
    fs_put(layer3);
    CHECK(ovl2 != NULL);
    if (ovl2 != NULL) {
        CHECK_INT(overlay_layer_count(ovl2), 4);
        CHECK_INT(vfs_stat(ovl2, "/etc/motd", &st), FS_ENOENT);
        CHECK_FILE(ovl2, "/etc/hostname", "boxos\n");
        CHECK_INT(vfs_dir_count(ovl2, "/etc"), 2);
        CHECK_INT(vfs_write(ovl2, "/greeting.txt", 0, "HELLO", 5), 5);
        CHECK_FILE(ovl2, "/greeting.txt", "HELLO from the base image\n");
        CHECK_FILE(ovl, "/greeting.txt", "hello from the base image\n");
        CHECK_INT(vfs_stat(overlay_layer(ovl2, 0), "/greeting.txt", &st), 0);
        CHECK_INT(vfs_stat(overlay_layer(ovl2, 1), "/greeting.txt", &st), FS_ENOENT);
        fs_put(ovl2);
    }
    fs_put(ovl);
    CHECK_INT(heap_used_bytes(), base);
}

void test_overlay_limits(void) {
    uint32_t base = heap_used_bytes();
    Fs *upper = ramfs_create(8);
    Fs *ovl = overlay_over(upper, open_image("base"));
    CHECK(ovl != NULL);
    if (ovl == NULL) {
        return;
    }
    FsStat st;
    Fs *up = overlay_layer(ovl, 0);
    CHECK_INT(vfs_write(ovl, "/greeting.txt", 0, "x", 1), FS_ENOSPC);
    CHECK_INT(vfs_stat(up, "/greeting.txt", &st), FS_ENOENT);
    CHECK_INT(ramfs_used(up), 0);
    CHECK_FILE(ovl, "/greeting.txt", "hello from the base image\n");

    CHECK_INT(vfs_create(ovl, "/small"), 0);
    CHECK_INT(vfs_write(ovl, "/small", 0, "12345", 5), 5);
    CHECK_INT(vfs_write(ovl, "/small", 5, "67890", 5), FS_ENOSPC);
    fs_put(ovl);

    Fs *lowers[8];
    for (int i = 0; i < 8; i++) {
        lowers[i] = open_image("tiny");
    }
    Fs *up2 = ramfs_create(0);
    CHECK(overlay_create(up2, lowers, 8) == NULL);
    Fs *ok = overlay_create(up2, lowers, 7);
    CHECK(ok != NULL);
    fs_put(ok);
    for (int i = 0; i < 8; i++) {
        fs_put(lowers[i]);
    }
    fs_put(up2);
    CHECK_INT(heap_used_bytes(), base);
}

void test_fs_leaks(void) {
    uint32_t base = heap_used_bytes();
    for (int round = 0; round < 20; round++) {
        Fs *lowers[2] = {open_image("tiny"), open_image("base")};
        Fs *upper = ramfs_create(0);
        Fs *ovl = overlay_create(upper, lowers, 2);
        fs_put(upper);
        fs_put(lowers[0]);
        fs_put(lowers[1]);
        if (ovl == NULL) {
            CHECK(false);
            return;
        }
        vfs_write(ovl, "/greeting.txt", 0, "x", 1);
        vfs_write(ovl, "/etc/motd", 0, "y", 1);
        vfs_mkdirs(ovl, "/a/b/c");
        vfs_write_file(ovl, "/a/b/c/file", "data", 4);
        vfs_unlink(ovl, "/etc/hostname");
        vfs_remove_all(ovl, "/bin");
        vfs_dir_count(ovl, "/");
        vfs_dir_count(ovl, "/etc");
        fs_put(ovl);
    }
    CHECK_INT(heap_used_bytes(), base);
}
