#include <config.h>
#include <constants.h>

#include <fs/filesystem.h>
#include <fs/pipe.h>
#include <fs/procfs.h>
#include <fs/console.h>
#include <drivers/keyboard.h>
#include <drivers/tty.h>
#include <drivers/framebuffer.h>

#include <lib/screen.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#define USER_VA_LIMIT (1ULL << USER_VA_BITS)

#define MAX_SYSCALL_IO_BYTES (1 * 1024 * 1024)

_Static_assert(sizeof(tty_termios_t) == 36, "tty_termios_t must match the Linux kernel termios layout");

#ifdef CONFIG_SYSCALL_ABI_LINUX

static bool fd_is_console(process_t* process, int fd) {
    vnode_t* vnode = process->fds[fd].vnode;
    return (!vnode && fd == 0) || vnode_is_console(vnode);
}

static bool nonblocking_console_would_block(process_t* process, int fd) {
    return fd_is_console(process, fd)
        && (process->fds[fd].flags & O_NONBLOCK)
        && !keyboard_available();
}

static size_t do_read(process_t* process, int fd, char* buf, size_t count, uintptr_t offset, bool update_offset) {
    if (!process) return -1;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        return -EBADF;
    }

    vnode_t* vnode = process->fds[fd].vnode;

    if (nonblocking_console_would_block(process, fd))
        return -EAGAIN;

    if (!vnode && fd == 0) {
        return keyboard_read(buf, count);
    }
    if (!vnode) return -EBADF;

    if (vnode->type == VNODE_TYPE_DIR) {
        return -21;
    }

    if (!vnode->ops || !vnode->ops->read) {
        return -EINVAL;
    }

    uint64_t bytes_read = 0;
    int res = vnode->ops->read(vnode, buf, count, offset, &bytes_read);
    if (res != 0) {
        return res;
    }

    if (update_offset) {
        process->fds[fd].offset += bytes_read;
    }

    return bytes_read;
}

static uintptr_t do_write(process_t* process, void* data, uintptr_t len, int fd) {
    if (!process) return -1;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        return -EBADF;
    }

    vnode_t* vnode = process->fds[fd].vnode;

    if (!vnode && (fd == 1 || fd == 2)) {
        user_print(data, len);
        return len;
    }
    if (!vnode) return -EBADF;

    if (vnode->type == VNODE_TYPE_DIR) {
        return -21; // -EISDIR
    }

    if (!vnode->ops || !vnode->ops->write) {
        return -30; // -EROFS
    }

    uint64_t bytes_written = 0;
    int res = vnode->ops->write(vnode, data, len, process->fds[fd].offset, &bytes_written);
    if (res != 0) {
        return res;
    }

    process->fds[fd].offset += bytes_written;
    return bytes_written;
}

SYSCALL_DEFINE_LINUX(read) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;
    void* ubuf = (void*)regs->arg2;
    size_t count = regs->arg3;

    if (count == 0) return SCRC(0);
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);
    if (count > MAX_SYSCALL_IO_BYTES) count = MAX_SYSCALL_IO_BYTES;
    if (!ubuf || !user_range_ok((uint64_t)ubuf, count)) return SCRC(-EFAULT);

    char* kbuf = malloc(count);
    if (!kbuf) return SCRC(-ENOMEM);

    size_t ret = do_read(process, fd, kbuf, count, process->fds[fd].offset, true);
    if (ret != (size_t)-1 && (int64_t)ret > 0) {
        if (copy_to_user(process, ubuf, kbuf, ret) != 0) {
            free(kbuf);
            return SCRC(-EFAULT);
        }
    }

    free(kbuf);
    return SCRC(ret);
}

SYSCALL_DEFINE_LINUX(pread64) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;
    void* ubuf = (void*)regs->arg2;
    size_t count = regs->arg3;
    uintptr_t offset = regs->arg4;

    if (count == 0) return SCRC(0);
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);
    if (count > MAX_SYSCALL_IO_BYTES) return SCRC(-EINVAL);
    if (!ubuf || !user_range_ok((uint64_t)ubuf, count)) return SCRC(-EFAULT);

    char* kbuf = malloc(count);
    if (!kbuf) return SCRC(-ENOMEM);

    size_t ret = do_read(process, fd, kbuf, count, offset, false);
    if (ret != (size_t)-1 && (int64_t)ret > 0) {
        if (copy_to_user(process, ubuf, kbuf, ret) != 0) {
            free(kbuf);
            return SCRC(-EFAULT);
        }
    }

    free(kbuf);
    return SCRC(ret);
}

static uintptr_t write_chunk_from_user(process_t* process, int fd, const char* ubuf, size_t len) {
    char* kbuf = malloc(len);
    if (!kbuf) return -ENOMEM;

    if (copy_from_user(process, kbuf, ubuf, len) != 0) {
        free(kbuf);
        return -EFAULT;
    }

    uintptr_t ret = do_write(process, kbuf, len, fd);
    free(kbuf);
    return ret;
}

static uintptr_t write_from_user(process_t* process, int fd, const char* ubuf, size_t count) {
    size_t done = 0;

    while (done < count) {
        size_t len = count - done;
        if (len > MAX_SYSCALL_IO_BYTES) len = MAX_SYSCALL_IO_BYTES;

        uintptr_t ret = write_chunk_from_user(process, fd, ubuf + done, len);
        if ((int64_t)ret < 0) return done ? done : ret;

        done += ret;
        if (ret < len) break;
    }

    return done;
}

SYSCALL_DEFINE_LINUX(write) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;
    void* ubuf = (void*)regs->arg2;
    size_t count = regs->arg3;

    if (count == 0) return SCRC(0);
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);
    if (!ubuf || !user_range_ok((uint64_t)ubuf, count)) return SCRC(-EFAULT);

    return SCRC(write_from_user(process, fd, ubuf, count));
}

SYSCALL_DEFINE_LINUX(writev) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;
    void* uiov = (void*)regs->arg2;
    int iovcnt = (int)regs->arg3;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);
    if (iovcnt <= 0 || iovcnt > 1024) return SCRC(-EINVAL);
    if (!uiov || !user_range_ok((uint64_t)uiov, (size_t)iovcnt * sizeof(iovec_t)))
        return SCRC(-EFAULT);

    iovec_t* iov = malloc((size_t)iovcnt * sizeof(iovec_t));
    if (!iov) return SCRC(-ENOMEM);

    if (copy_from_user(process, iov, uiov, (size_t)iovcnt * sizeof(iovec_t)) != 0) {
        free(iov);
        return SCRC(-EFAULT);
    }

    size_t total = 0;

    for (int i = 0; i < iovcnt; i++) {
        void* ubase = iov[i].iov_base;
        size_t len  = iov[i].iov_len;

        if (len == 0) continue;
        if (len > MAX_SYSCALL_IO_BYTES) {
            free(iov);
            return SCRC(-EINVAL);
        }
        if (!ubase || !user_range_ok((uint64_t)ubase, len)) {
            free(iov);
            return SCRC(-EFAULT);
        }

        char* kbuf = malloc(len);
        if (!kbuf) {
            free(iov);
            return SCRC(-ENOMEM);
        }

        if (copy_from_user(process, kbuf, ubase, len) != 0) {
            free(kbuf);
            free(iov);
            return SCRC(-EFAULT);
        }

        size_t ret = do_write(process, kbuf, len, fd);
        free(kbuf);

        if (ret == (uintptr_t)-EBADF) {
            if (total == 0) {
                free(iov);
                return SCRC(-EBADF);
            }
            break;
        }
        total += ret;

        if (ret < len) break;
    }

    free(iov);
    return SCRC(total);
}

static bool is_keyboard_ioctl(unsigned long cmd) {
    return cmd == KDGKBTYPE || cmd == KDGKBMODE || cmd == KDSKBMODE;
}

static int ioctl_keyboard(process_t* process, unsigned long cmd, void* arg) {
    if (cmd == KDSKBMODE)
        return keyboard_set_mode((int)(uint64_t)arg, process->pid) ? 0 : -EINVAL;

    if (!arg) return -EFAULT;

    if (cmd == KDGKBTYPE) {
        char type = KB_101;
        return copy_to_user(process, arg, &type, sizeof(type)) == 0 ? 0 : -EFAULT;
    }

    int mode = keyboard_get_mode();
    return copy_to_user(process, arg, &mode, sizeof(mode)) == 0 ? 0 : -EFAULT;
}

static bool is_tty_ioctl(unsigned long cmd) {
    return cmd == TCGETS || cmd == TCSETS || cmd == TCSETSW || cmd == TCSETSF
        || cmd == TIOCGPGRP || cmd == TIOCSPGRP || cmd == TIOCGWINSZ;
}

static bool fd_is_tty(process_t* process, int fd) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return false;

    vnode_t* vnode = process->fds[fd].vnode;
    return (!vnode && fd <= 2) || vnode_is_console(vnode);
}

static int ioctl_winsize_get(process_t* process, void* arg) {
    struct winsize winsize = {0};
    winsize.ws_col = framebuffer_get_width() / framebuffer_font_width();
    winsize.ws_row = framebuffer_get_height() / framebuffer_font_height();
    return (arg && copy_to_user(process, arg, &winsize, sizeof(winsize)) == 0) ? 0 : -EFAULT;
}

static int ioctl_termios_get(process_t* process, void* arg) {
    tty_termios_t tos;
    tty_termios_get(&tos);
    return (arg && copy_to_user(process, arg, &tos, sizeof(tos)) == 0) ? 0 : -EFAULT;
}

static int ioctl_termios_set(process_t* process, void* arg) {
    tty_termios_t tos;
    if (!arg || copy_from_user(process, &tos, arg, sizeof(tos)) != 0)
        return -EFAULT;

    tty_termios_set(&tos);
    return 0;
}

static int ioctl_pgrp_get(process_t* process, void* arg) {
    int pgrp = (int)tty_foreground_pgrp(process);
    return (arg && copy_to_user(process, arg, &pgrp, sizeof(pgrp)) == 0) ? 0 : -EFAULT;
}

static int ioctl_pgrp_set(process_t* process, void* arg) {
    int pgrp;
    if (!arg || copy_from_user(process, &pgrp, arg, sizeof(pgrp)) != 0)
        return -EFAULT;

    return tty_set_foreground_pgrp(process, pgrp);
}

static int ioctl_tty(process_t* process, unsigned long cmd, void* arg) {
    switch (cmd) {
    case TCGETS:     return ioctl_termios_get(process, arg);
    case TIOCGPGRP:  return ioctl_pgrp_get(process, arg);
    case TIOCSPGRP:  return ioctl_pgrp_set(process, arg);
    case TIOCGWINSZ: return ioctl_winsize_get(process, arg);
    default:         return ioctl_termios_set(process, arg);
    }
}

static syscall_result_t set_nonblock_ioctl(process_t* process, int fd, const void* uarg) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return SCRC(-EBADF);

    int enabled;
    if (copy_from_user(process, &enabled, uarg, sizeof(enabled)) != 0) return SCRC(-EFAULT);

    file_desc_t* desc = &process->fds[fd];
    desc->flags = enabled ? desc->flags | O_NONBLOCK : desc->flags & ~O_NONBLOCK;
    fd_apply_nonblock(desc->vnode, enabled);
    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(ioctl) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = (int)regs->arg1;
    unsigned long cmd = regs->arg2;
    void* arg = (void*)regs->arg3;

    if (cmd == FIONBIO)
        return set_nonblock_ioctl(process, fd, arg);

    if (fd >= 0 && fd < MAX_FILES_PER_PROCESS && process->fds[fd].used) {
        vnode_t* node = process->fds[fd].vnode;
        if (node && node->ops && node->ops->ioctl)
            return SCRC(node->ops->ioctl(node, process, cmd, arg));
    }

    if (is_keyboard_ioctl(cmd)) {
        return SCRC(ioctl_keyboard(process, cmd, arg));
    }

    if (is_tty_ioctl(cmd))
        return SCRC(fd_is_tty(process, fd) ? ioctl_tty(process, cmd, arg) : -VFS_ENOTTY);

    if (cmd == KDSETMODE) {
        /* the argument is the mode itself, not a pointer */
        if ((uint64_t)arg == KD_GRAPHICS)
            framebuffer_set_graphics(true, process->pid);
        else if ((uint64_t)arg == KD_TEXT)
            framebuffer_set_graphics(false, 0);
        else
            return SCRC(-EINVAL);
    } else if (cmd == KDGETMODE) {
        int mode = framebuffer_is_graphics() ? KD_GRAPHICS : KD_TEXT;
        if (!arg || copy_to_user(process, arg, &mode, sizeof(mode)) != 0)
            return SCRC(-EFAULT);
    }

    return SCRC(0);
}

static int do_mkdir(process_t* process, int dfd, const char* upath) {
    char path[VFS_PATH_MAX];
    if (!upath) return -EFAULT;
    int plen = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (plen < 0) return plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT;

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dfd, path, resolved);
    if (res != 0) return res;

    res = vfs_mkdir(resolved);
    dprintk("Syscall", "mkdir %s (%s), code %d", path, resolved, res);
    return res;
}

SYSCALL_DEFINE_LINUX(mkdir) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_mkdir(process, VFS_AT_FDCWD, (const char*)regs->arg1));
}

SYSCALL_DEFINE_LINUX(mkdirat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_mkdir(process, (int)regs->arg1, (const char*)regs->arg2));
}

SYSCALL_DEFINE_LINUX(prlimit64) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int pid = (int)regs->arg1;
    uint32_t resource = (uint32_t)regs->arg2;
    void* unew = (void*)regs->arg3;
    void* uold = (void*)regs->arg4;

    if (pid != 0 && (uint32_t)pid != process->pid) return SCRC(-ESRCH);
    if (resource >= RLIM_NLIMITS) return SCRC(-EINVAL);

    if (uold) {
        struct rlimit64 out = {
            .rlim_cur = RLIM_INFINITY,
            .rlim_max = RLIM_INFINITY,
        };
        if (resource == RLIMIT_NOFILE) {
            out.rlim_cur = MAX_FILES_PER_PROCESS;
            out.rlim_max = MAX_FILES_PER_PROCESS;
        }
        if (copy_to_user(process, uold, &out, sizeof(out)) != 0)
            return SCRC(-EFAULT);
    }

    (void)unew;

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(close_range) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t first = regs->arg1;
    uint64_t last = regs->arg2;
    uint64_t flags = regs->arg3;

    if (flags & ~(uint64_t)(CLOSE_RANGE_UNSHARE | CLOSE_RANGE_CLOEXEC)) return SCRC(-EINVAL);
    if (first > last) return SCRC(-EINVAL);

    if (first >= MAX_FILES_PER_PROCESS) return SCRC(0);
    if (last >= MAX_FILES_PER_PROCESS) last = MAX_FILES_PER_PROCESS - 1;

    for (uint64_t fd = first; fd <= last; fd++) {
        if (!process->fds[fd].used) continue;

        if (flags & CLOSE_RANGE_CLOEXEC) {
            process->fds[fd].flags |= O_CLOEXEC;
            continue;
        }

        fd_entry_release(&process->fds[fd]);
    }

    return SCRC(0);
}

#define PIPE2_VALID_FLAGS (O_CLOEXEC | O_NONBLOCK | O_DIRECT)

static int do_pipe(process_t* process, int* ufds, int flags) {
    if (flags & ~PIPE2_VALID_FLAGS) return -EINVAL;
    if (!ufds || !user_range_ok((uint64_t)(uintptr_t)ufds, 2 * sizeof(int))) return -EFAULT;

    int slot[2] = { -1, -1 };
    int found = 0;
    for (int i = 0; i < MAX_FILES_PER_PROCESS && found < 2; i++) {
        if (!process->fds[i].used) slot[found++] = i;
    }
    if (found < 2) return -EMFILE;

    vnode_t* rnode = NULL;
    vnode_t* wnode = NULL;
    int err = pipe_create(&rnode, &wnode, !!(flags & O_NONBLOCK));
    if (err) return err;

    int out[2] = { slot[0], slot[1] };
    if (copy_to_user(process, ufds, out, sizeof(out)) != 0) {
        rnode->ops->release(rnode);
        wnode->ops->release(wnode);
        return -EFAULT;
    }

    int fdflags = flags & (O_CLOEXEC | O_NONBLOCK);

    file_desc_t* r = &process->fds[slot[0]];
    r->vnode = rnode;
    r->offset = 0;
    r->flags = O_RDONLY | fdflags;
    r->path[0] = '\0';
    r->used = true;

    file_desc_t* w = &process->fds[slot[1]];
    w->vnode = wnode;
    w->offset = 0;
    w->flags = O_WRONLY | fdflags;
    w->path[0] = '\0';
    w->used = true;

    dprintk("Syscall", "pipe2 -> read fd %d, write fd %d, flags %p", slot[0], slot[1], (uint64_t)flags);
    return 0;
}

SYSCALL_DEFINE_LINUX(pipe2) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_pipe(process, (int*)regs->arg1, (int)regs->arg2));
}

SYSCALL_DEFINE_LINUX(pipe) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_pipe(process, (int*)regs->arg1, 0));
}

SYSCALL_DEFINE_LINUX(sync) {
    (void)regs; (void)process; (void)thread;
    return SCRC(0);
}

#define MOUNT_PATH_MAX 256
#define MOUNT_TYPE_MAX 64

#define MS_MGC_VAL 0xC0ED0000UL
#define MS_MGC_MSK 0xFFFF0000UL

static int copy_user_string(process_t* process, const char* user, char* out, size_t max) {
    if (!user || max == 0) return -EFAULT;

    int len = strncpy_from_user(process, out, user, max);
    if (len == -UACCESS_ENAMETOOLONG) return -ENAMETOOLONG;
    if (len < 0) return -EFAULT;
    return 0;
}

static int resolve_user_path(process_t* process, const char* raw, char* out) {
    char norm[VFS_PATH_MAX];

    int err = vfs_resolve_path(process->cwd, raw, norm);
    if (err) return err;

    int fd = procfs_parse_fd_path(norm, process->pid);
    if (fd < 0) {
        memcpy(out, norm, strlen(norm) + 1);
        return 0;
    }

    if (fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used || !process->fds[fd].path[0]) {
        return -ENOENT;
    }

    memcpy(out, process->fds[fd].path, strlen(process->fds[fd].path) + 1);
    return 0;
}

SYSCALL_DEFINE_LINUX(mount) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    const char* user_source = (const char*)regs->arg1;
    const char* user_target = (const char*)regs->arg2;
    const char* user_type   = (const char*)regs->arg3;
    unsigned long flags     = (unsigned long)regs->arg4;

    char source[MOUNT_PATH_MAX];
    char target[MOUNT_PATH_MAX];
    char type[MOUNT_TYPE_MAX];
    char resolved[VFS_PATH_MAX];

    int err = copy_user_string(process, user_target, target, sizeof(target));
    if (err) return SCRC(err);

    err = resolve_user_path(process, target, resolved);
    if (err) return SCRC(err);
    memcpy(target, resolved, strlen(resolved) + 1);

    source[0] = '\0';
    if (user_source) {
        err = copy_user_string(process, user_source, source, sizeof(source));
        if (err) return SCRC(err);
    }

    type[0] = '\0';
    if (user_type) {
        err = copy_user_string(process, user_type, type, sizeof(type));
        if (err) return SCRC(err);
    }

    if ((flags & MS_MGC_MSK) == MS_MGC_VAL) flags &= ~MS_MGC_MSK;

    if ((flags & VFS_MS_BIND) && !(flags & VFS_MS_REMOUNT) && user_source) {
        err = resolve_user_path(process, source, resolved);
        if (err) return SCRC(err);
        memcpy(source, resolved, strlen(resolved) + 1);
    }

    int res;

    if (flags & VFS_MS_REMOUNT) {
        res = vfs_remount(target, flags);
    } else if (flags & VFS_MS_BIND) {
        res = user_source ? vfs_bind_mount(source, target) : -EINVAL;
    } else if (flags & (VFS_MS_SHARED | VFS_MS_PRIVATE | VFS_MS_SLAVE | VFS_MS_UNBINDABLE)) {
        vnode_t* node = NULL;
        res = vfs_lookup(target, &node) == 0 ? 0 : -ENOENT;
    } else if (flags & VFS_MS_MOVE) {
        res = -ENOSYS;
    } else {
        res = user_type ? vfs_mount(type, user_source ? source : NULL, target, flags) : -EINVAL;
    }

    dprintk("Syscall", "mount %s on %s, code %d", type, target, res);
    return SCRC(res);
}

SYSCALL_DEFINE_LINUX(umount2) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    char target[MOUNT_PATH_MAX];
    char resolved[VFS_PATH_MAX];

    int err = copy_user_string(process, (const char*)regs->arg1, target, sizeof(target));
    if (err) return SCRC(err);

    err = resolve_user_path(process, target, resolved);
    if (err) return SCRC(err);

    int res = vfs_umount(resolved, (int)regs->arg2);
    dprintk("Syscall", "umount2 %s, code %d", target, res);
    return SCRC(res);
}

SYSCALL_DEFINE_LINUX(chdir) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    char raw[VFS_PATH_MAX];
    char resolved[VFS_PATH_MAX];

    int err = copy_user_string(process, (const char*)regs->arg1, raw, sizeof(raw));
    if (err) return SCRC(err);

    err = process_resolve_at(process, VFS_AT_FDCWD, raw, resolved);
    if (err) return SCRC(err);

    vnode_t* node = NULL;
    if (vfs_lookup(resolved, &node) != 0 || !node) return SCRC(-ENOENT);
    if (node->type != VNODE_TYPE_DIR) return SCRC(-ENOTDIR);

    err = process_chdir(process, resolved);
    dprintk("Syscall", "chdir %s -> %s, code %d", raw, resolved, err);
    return SCRC(err);
}

SYSCALL_DEFINE_LINUX(fchdir) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = (int)regs->arg1;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        return SCRC(-EBADF);
    }

    file_desc_t* desc = &process->fds[fd];
    if (!desc->vnode || desc->vnode->type != VNODE_TYPE_DIR) return SCRC(-ENOTDIR);
    if (!desc->path[0]) return SCRC(-ENOENT);

    int err = process_chdir(process, desc->path);
    dprintk("Syscall", "fchdir %d -> %s, code %d", fd, desc->path, err);
    return SCRC(err);
}

#endif
