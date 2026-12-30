#include <config.h>

#include <exec/process.h>
#include <fs/filesystem.h>
#include <lib/string.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define STATFS_BLOCK_SIZE 4096
#define STATFS_NAME_MAX   255

struct linux_statfs {
    uint64_t f_type;
    uint64_t f_bsize;
    uint64_t f_blocks;
    uint64_t f_bfree;
    uint64_t f_bavail;
    uint64_t f_files;
    uint64_t f_ffree;
    uint64_t f_fsid;
    uint64_t f_namelen;
    uint64_t f_frsize;
    uint64_t f_flags;
    uint64_t f_spare[4];
};

static int statfs_to_user(process_t* process, uint64_t magic, void* ubuf) {
    struct linux_statfs out = {
        .f_type = magic,
        .f_bsize = STATFS_BLOCK_SIZE,
        .f_frsize = STATFS_BLOCK_SIZE,
        .f_namelen = STATFS_NAME_MAX,
    };

    return copy_to_user(process, ubuf, &out, sizeof(out)) != 0 ? -EFAULT : 0;
}

SYSCALL_DEFINE_LINUX(statfs) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    char path[VFS_PATH_MAX];
    int len = strncpy_from_user(process, path, (const char*)regs->arg1, VFS_PATH_MAX);
    if (len == -UACCESS_ENAMETOOLONG) return SCRC(-ENAMETOOLONG);
    if (len < 0) return SCRC(-EFAULT);

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, VFS_AT_FDCWD, path, resolved);
    if (res != 0) return SCRC(res);

    vnode_t* vnode = NULL;
    res = vfs_open(resolved, 0, &vnode);
    if (res != 0) return SCRC(res);
    if (vnode->ops && vnode->ops->release) vnode->ops->release(vnode);

    return SCRC(statfs_to_user(process, vfs_mount_magic(resolved), (void*)regs->arg2));
}

SYSCALL_DEFINE_LINUX(fstatfs) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = (int)regs->arg1;
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return SCRC(-EBADF);

    return SCRC(statfs_to_user(process, vfs_mount_magic(process->fds[fd].path), (void*)regs->arg2));
}

#endif
