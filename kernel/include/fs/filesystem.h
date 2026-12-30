#pragma once

#include <types.h>
#include <constants.h>
#include <fs/vnode.h>
#include <fs/mount.h>
#include <fs/path.h>

#define O_RDONLY    0x0000
#define O_WRONLY    0x0001
#define O_RDWR      0x0002
#define O_CREAT     0x0040
#define O_EXCL      0x0080
#define O_NOCTTY    0x0100
#define O_TRUNC     0x0200
#define O_APPEND    0x0400
#define O_NONBLOCK  0x0800
#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
#define O_DIRECTORY 0x4000
#else
#define O_DIRECTORY 0x10000
#endif
#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
#define O_DIRECT    0x10000
#else
#define O_DIRECT    0x4000
#endif
#define O_CLOEXEC   0x80000

#define VFS_AT_FDCWD     (-100)

void vfs_init(void);
int vfs_lookup(const char *path, vnode_t **result);
int vfs_open(const char *path, int flags, vnode_t **result);
int vfs_mkdir(const char *path);
int vfs_unlink(const char *path, bool rmdir);
int vfs_link(const char *oldpath, const char *newpath);
int vfs_readlink(const char *path, char *buffer, uint64_t size, uint64_t *length);

extern filesystem_driver_t ramfs_driver;
extern filesystem_driver_t tarfs_driver;
extern filesystem_driver_t cgroupfs_driver;

const vnode_ops_t *ramfs_driver_ops(void);

void tarfs_set_image(const uint8_t* data, uint64_t size);
