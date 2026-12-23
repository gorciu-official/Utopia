#include <exec/unix/socket.h>
#include <config.h>
#include <constants.h>

#include <fs/console.h>
#include <fs/filesystem.h>
#include <fs/pipe.h>

#include <lib/screen.h>
#include <lib/string.h>

#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

static inline bool fd_valid(process_t* process, int fd) {
    return fd >= 0 && fd < MAX_FILES_PER_PROCESS && process->fds[fd].used;
}

static int fd_lowest_free(process_t* process, int min) {
    for (int i = min; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) return i;
    }
    return -EMFILE;
}

static int fd_dup_into(process_t* process, int oldfd, int newfd, bool cloexec) {
    file_desc_t copy = process->fds[oldfd];

    if (!copy.vnode && oldfd <= 2) copy.vnode = console_vnode();

    fd_entry_ref(&copy);

    if (process->fds[newfd].used) fd_entry_release(&process->fds[newfd]);

    copy.flags = (copy.flags & ~O_CLOEXEC) | (cloexec ? O_CLOEXEC : 0);
    copy.used = true;
    process->fds[newfd] = copy;

    return newfd;
}

SYSCALL_DEFINE_LINUX(dup) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int oldfd = (int)regs->arg1;
    if (!fd_valid(process, oldfd)) return SCRC(-EBADF);

    int newfd = fd_lowest_free(process, 0);
    if (newfd < 0) return SCRC(newfd);

    return SCRC(fd_dup_into(process, oldfd, newfd, false));
}

SYSCALL_DEFINE_LINUX(dup2) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int oldfd = (int)regs->arg1;
    int newfd = (int)regs->arg2;

    if (!fd_valid(process, oldfd)) return SCRC(-EBADF);
    if (newfd < 0 || newfd >= MAX_FILES_PER_PROCESS) return SCRC(-EBADF);
    if (oldfd == newfd) return SCRC(newfd);

    return SCRC(fd_dup_into(process, oldfd, newfd, false));
}

SYSCALL_DEFINE_LINUX(dup3) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int oldfd = (int)regs->arg1;
    int newfd = (int)regs->arg2;
    int flags = (int)regs->arg3;

    if (flags & ~O_CLOEXEC) return SCRC(-EINVAL);
    if (oldfd == newfd) return SCRC(-EINVAL);
    if (!fd_valid(process, oldfd)) return SCRC(-EBADF);
    if (newfd < 0 || newfd >= MAX_FILES_PER_PROCESS) return SCRC(-EBADF);

    return SCRC(fd_dup_into(process, oldfd, newfd, !!(flags & O_CLOEXEC)));
}

void fd_apply_nonblock(vnode_t* node, bool nonblock) {
    if (vnode_is_pipe(node))
        pipe_set_nonblock(node, nonblock);
    if (vnode_is_unix_socket(node))
        unix_socket_set_nonblock(unix_socket_from_vnode(node), nonblock);
}

SYSCALL_DEFINE_LINUX(fcntl) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = (int)regs->arg1;
    int cmd = (int)regs->arg2;
    uint64_t arg = regs->arg3;

    if (!fd_valid(process, fd)) return SCRC(-EBADF);

    file_desc_t* desc = &process->fds[fd];

    switch (cmd) {
    case F_DUPFD:
    case F_DUPFD_CLOEXEC: {
        if ((int64_t)arg < 0 || arg >= MAX_FILES_PER_PROCESS) return SCRC(-EINVAL);

        int newfd = fd_lowest_free(process, (int)arg);
        if (newfd < 0) return SCRC(newfd);

        return SCRC(fd_dup_into(process, fd, newfd, cmd == F_DUPFD_CLOEXEC));
    }

    case F_GETFD:
        return SCRC((desc->flags & O_CLOEXEC) ? FD_CLOEXEC : 0);

    case F_SETFD:
        if (arg & FD_CLOEXEC) desc->flags |= O_CLOEXEC;
        else desc->flags &= ~O_CLOEXEC;
        return SCRC(0);

    case F_GETFL: {
        int flags = desc->flags & ~O_CLOEXEC;

        if (vnode_is_pipe(desc->vnode)) {
            if (pipe_get_nonblock(desc->vnode)) flags |= O_NONBLOCK;
            else flags &= ~O_NONBLOCK;
        }
        return SCRC(flags);
    }

    case F_SETFL: {
        const int settable = O_NONBLOCK | O_APPEND;
        desc->flags = (desc->flags & ~settable) | ((int)arg & settable);

        fd_apply_nonblock(desc->vnode, !!((int)arg & O_NONBLOCK));
        return SCRC(0);
    }

    case F_GETPIPE_SZ:
    case F_SETPIPE_SZ:
        if (!vnode_is_pipe(desc->vnode)) return SCRC(-EBADF);
        return SCRC(PIPE_BUF_SIZE);

    default:
        return SCRC(-EINVAL);
    }
}

static int do_unlink(process_t* process, int dirfd, const char* upath, bool rmdir) {
    if (!upath) return -EFAULT;

    char path[VFS_PATH_MAX];
    int plen = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (plen < 0) return plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dirfd, path, resolved);
    if (res != 0) return res;

    res = vfs_unlink(resolved, rmdir);
    dprintk("Syscall", "%s %s (%s), code %d", rmdir ? "rmdir" : "unlink", path, resolved, res);
    return res;
}

SYSCALL_DEFINE_LINUX(unlinkat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int flags = (int)regs->arg3;
    if (flags & ~AT_REMOVEDIR) return SCRC(-EINVAL);

    return SCRC(do_unlink(process, (int)regs->arg1, (const char*)regs->arg2, !!(flags & AT_REMOVEDIR)));
}

SYSCALL_DEFINE_LINUX(unlink) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_unlink(process, VFS_AT_FDCWD, (const char*)regs->arg1, false));
}

static int do_link(process_t* process, int olddirfd, const char* uoldpath, int newdirfd, const char* unewpath) {
    if (!uoldpath || !unewpath) return -EFAULT;

    char oldpath[VFS_PATH_MAX];
    int plen = strncpy_from_user(process, oldpath, uoldpath, VFS_PATH_MAX);
    if (plen < 0) return plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;

    char newpath[VFS_PATH_MAX];
    plen = strncpy_from_user(process, newpath, unewpath, VFS_PATH_MAX);
    if (plen < 0) return plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;

    char old_resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, olddirfd, oldpath, old_resolved);
    if (res != 0) return res;

    char new_resolved[VFS_PATH_MAX];
    res = process_resolve_at(process, newdirfd, newpath, new_resolved);
    if (res != 0) return res;

    res = vfs_link(old_resolved, new_resolved);
    dprintk("Syscall", "link %s -> %s, code %d", old_resolved, new_resolved, res);
    return res;
}

SYSCALL_DEFINE_LINUX(linkat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int flags = (int)regs->arg5;
    if (flags & ~AT_SYMLINK_FOLLOW) return SCRC(-EINVAL);

    return SCRC(do_link(process, (int)regs->arg1, (const char*)regs->arg2, (int)regs->arg3, (const char*)regs->arg4));
}

SYSCALL_DEFINE_LINUX(link) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_link(process, VFS_AT_FDCWD, (const char*)regs->arg1, VFS_AT_FDCWD, (const char*)regs->arg2));
}

static int do_readlink(process_t* process, int dirfd, const char* upath, char* ubuffer, int64_t bufsiz) {
    if (!upath || !ubuffer) return -EFAULT;
    if (bufsiz <= 0) return -EINVAL;

    char path[VFS_PATH_MAX];
    int plen = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (plen < 0) return plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;
    if (!path[0]) return -ENOENT;

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dirfd, path, resolved);
    if (res != 0) return res;

    char target[VFS_PATH_MAX];
    uint64_t length = 0;
    uint64_t capacity = (uint64_t)bufsiz < sizeof(target) ? (uint64_t)bufsiz : sizeof(target);

    res = vfs_readlink(resolved, target, capacity, &length);
    dprintk("Syscall", "readlink %s, code %d", resolved, res);
    if (res != 0) return res;

    if (copy_to_user(process, ubuffer, target, length) != 0) return -EFAULT;
    return (int)length;
}

SYSCALL_DEFINE_LINUX(readlinkat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_readlink(process, (int)regs->arg1, (const char*)regs->arg2, (char*)regs->arg3, (int64_t)regs->arg4));
}

SYSCALL_DEFINE_LINUX(readlink) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_readlink(process, VFS_AT_FDCWD, (const char*)regs->arg1, (char*)regs->arg2, (int64_t)regs->arg3));
}

SYSCALL_DEFINE_LINUX(rmdir) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_unlink(process, VFS_AT_FDCWD, (const char*)regs->arg1, true));
}

#endif
