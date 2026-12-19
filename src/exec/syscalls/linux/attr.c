#include <config.h>

#include <fs/filesystem.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define PERMISSION_BITS 07777

static int lookup_user_path(process_t* process, int dfd, const char* upath, vnode_t** out) {
    char path[VFS_PATH_MAX];
    if (!upath) return -EFAULT;

    int len = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (len < 0) return len == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;

    char resolved[VFS_PATH_MAX];
    int err = process_resolve_at(process, dfd, path, resolved);
    if (err) return err;

    return vfs_open(resolved, 0, out);
}

static int lookup_fd_vnode(process_t* process, int fd, vnode_t** out) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return -EBADF;

    *out = process->fds[fd].vnode;
    return 0;
}

static void apply_mode(vnode_t* vnode, uint32_t mode) {
    vnode->mode = mode & PERMISSION_BITS;
    vnode->mode_set = true;
}

static int chmod_vnode(vnode_t* vnode, uint32_t mode) {
    if (vnode) apply_mode(vnode, mode);
    return 0;
}

static int chmod_path(process_t* process, int dfd, const char* upath, uint32_t mode) {
    vnode_t* vnode = NULL;
    int err = lookup_user_path(process, dfd, upath, &vnode);
    return err ? err : chmod_vnode(vnode, mode);
}

static int chown_path(process_t* process, int dfd, const char* upath) {
    vnode_t* vnode = NULL;
    return lookup_user_path(process, dfd, upath, &vnode);
}

SYSCALL_DEFINE_LINUX(chmod) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(chmod_path(process, VFS_AT_FDCWD, (const char*)regs->arg1, (uint32_t)regs->arg2));
}

SYSCALL_DEFINE_LINUX(fchmodat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(chmod_path(process, (int)regs->arg1, (const char*)regs->arg2, (uint32_t)regs->arg3));
}

SYSCALL_DEFINE_LINUX(fchmod) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    vnode_t* vnode = NULL;
    int err = lookup_fd_vnode(process, (int)regs->arg1, &vnode);
    return SCRC(err ? err : chmod_vnode(vnode, (uint32_t)regs->arg2));
}

SYSCALL_DEFINE_LINUX(chown) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(chown_path(process, VFS_AT_FDCWD, (const char*)regs->arg1));
}

SYSCALL_DEFINE_LINUX(fchownat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(chown_path(process, (int)regs->arg1, (const char*)regs->arg2));
}

SYSCALL_DEFINE_LINUX(fchown) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    vnode_t* vnode = NULL;
    return SCRC(lookup_fd_vnode(process, (int)regs->arg1, &vnode));
}

#endif
