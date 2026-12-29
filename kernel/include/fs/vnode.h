#pragma once

#include <types.h>

#define VFS_PATH_MAX     256

#define VFS_EPERM         1
#define VFS_ENOENT        2
#define VFS_EIO           5
#define VFS_EBADF         9
#define VFS_ENOMEM       12
#define VFS_EACCES       13
#define VFS_EFAULT       14
#define VFS_EBUSY        16
#define VFS_EEXIST       17
#define VFS_EXDEV        18
#define VFS_ENODEV       19
#define VFS_ENOTDIR      20
#define VFS_EISDIR       21
#define VFS_EINVAL       22
#define VFS_ENOTTY       25
#define VFS_EFBIG        27
#define VFS_ENOSPC       28
#define VFS_EROFS        30
#define VFS_EMLINK       31
#define VFS_ERANGE       34
#define VFS_ENAMETOOLONG 36
#define VFS_ENOSYS       38
#define VFS_ENOTEMPTY    39

#define VFS_DT_FIFO       1
#define VFS_DT_CHR        2
#define VFS_DT_DIR        4
#define VFS_DT_REG        8
#define VFS_DT_LNK       10

typedef enum {
    VNODE_TYPE_FILE = 0,
    VNODE_TYPE_DIR = 1,
    VNODE_TYPE_FIFO = 2,
    VNODE_TYPE_SOCKET = 3,
    VNODE_TYPE_CHR = 4
} vnode_type_t;

struct vnode;
struct process;
struct filesystem_mount;

typedef struct vfs_dirent {
    uint64_t ino;
    uint64_t off;
    uint8_t type;
    const char *name;
} vfs_dirent_t;

typedef struct vnode_ops {
    int (*lookup)(struct vnode *parent, const char *name, struct vnode **result);
    int (*create)(struct vnode *parent, const char *name, struct vnode **result);
    int (*mkdir)(struct vnode *parent, const char *name, struct vnode **result);
    int (*read)(struct vnode *node, void *buffer, uint64_t size, uint64_t offset, uint64_t *bytes_read);
    int (*write)(struct vnode *node, const void *buffer, uint64_t size, uint64_t offset, uint64_t *bytes_written);
    int (*readdir)(struct vnode *node, uint64_t index, vfs_dirent_t *entry);
    int (*unlink)(struct vnode *parent, const char *name, bool dir);
    int (*link)(struct vnode *parent, const char *name, struct vnode *target);
    int (*readlink)(struct vnode *parent, const char *name, char *buffer, uint64_t size, uint64_t *length);
    void (*ref)(struct vnode *node);
    void (*release)(struct vnode *node);
    short (*poll)(struct vnode *node, short events);
    int (*ioctl)(struct vnode *node, struct process *proc, unsigned long cmd, void *arg);
    int (*mmap)(struct vnode *node, uint64_t offset, uint64_t length, uint64_t *phys_out);
} vnode_ops_t;

typedef struct vnode {
    const vnode_ops_t *ops;

    vnode_type_t type;
    uint64_t size;
    uint32_t nlink;

    uint32_t mode;
    bool mode_set;
    bool write_combining;

    struct filesystem_mount *mount;
    void *fs_private;
} vnode_t;
