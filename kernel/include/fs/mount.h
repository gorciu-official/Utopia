#pragma once

#include <fs/vnode.h>

#define VFS_MS_RDONLY      0x00000001UL
#define VFS_MS_NOSUID      0x00000002UL
#define VFS_MS_NODEV       0x00000004UL
#define VFS_MS_NOEXEC      0x00000008UL
#define VFS_MS_REMOUNT     0x00000020UL
#define VFS_MS_BIND        0x00001000UL
#define VFS_MS_MOVE        0x00002000UL
#define VFS_MS_REC         0x00004000UL
#define VFS_MS_UNBINDABLE  0x00020000UL
#define VFS_MS_PRIVATE     0x00040000UL
#define VFS_MS_SLAVE       0x00080000UL
#define VFS_MS_SHARED      0x00100000UL

#define VFS_MNT_FORCE      0x1
#define VFS_MNT_DETACH     0x2

typedef struct filesystem_driver {
    const char *name;

    int (*mount)(struct filesystem_mount *mount, const char *source, const char *target);
    int (*unmount)(struct filesystem_mount *mount);
} filesystem_driver_t;

typedef struct filesystem_mount {
    vnode_t *root;
    void *fs_private;
    filesystem_driver_t *fs;

    char *target;
    unsigned long flags;
    uint64_t magic;
} filesystem_mount_t;

uint64_t vfs_mount_magic(const char *path);

typedef void (*vfs_mount_visitor_t)(const filesystem_mount_t *mount, void *ctx);
typedef void (*vfs_driver_visitor_t)(const filesystem_driver_t *driver, void *ctx);

int vfs_register_driver(filesystem_driver_t *driver);
void vfs_for_each_driver(vfs_driver_visitor_t visit, void *ctx);
void vfs_for_each_mount(vfs_mount_visitor_t visit, void *ctx);

int vfs_mount(const char *type, const char *source, const char *target, unsigned long flags);
int vfs_remount(const char *target, unsigned long flags);
int vfs_bind_mount(const char *source, const char *target);
int vfs_umount(const char *target, int flags);
