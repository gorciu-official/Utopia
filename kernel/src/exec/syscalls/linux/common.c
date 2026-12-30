#include <constants.h>
#include <config.h>

#include <drivers/framebuffer.h>
#include <drivers/keyboard.h>
#include <drivers/clock.h>
#include <fs/filesystem.h>
#include <fs/console.h>

#include <exec/process.h>
#include <exec/unix/pgroup.h>
#include <exec/scheduler.h>
#include <exec/loaders/elf.h>

#include <lib/screen.h>
#include <lib/string.h>
#include <lib/extensions.h>

#include <kernel/panic.h>

#include <mm/vmm.h>
#include <mm/user.h>
#include <mm/pmm.h>
#include <arch/memory.h>
#include <arch/common.h>

#ifdef CONFIG_SYSCALL_ABI_LINUX

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
#include <arch/x86_64/common.h>
#include <arch/x86_64/msr.h>
#include <drivers/arch-specific/ps2.h>
#endif

#include "../common.h"
#include "common.h"

static int copy_user_path(process_t* process, const char* upath, char* out) {
    if (!upath) return -EFAULT;

    int len = strncpy_from_user(process, out, upath, VFS_PATH_MAX);
    if (len == -UACCESS_ENAMETOOLONG) return -ENAMETOOLONG;
    if (len < 0) return -EFAULT;
    return 0;
}

static uint32_t vnode_link_count(const vnode_t* vnode) {
    return vnode->nlink ? vnode->nlink : 1;
}

static void fd_record_path(process_t* process, int fd, const char* resolved) {
    memcpy(process->fds[fd].path, resolved, strlen(resolved) + 1);
}

SYSCALL_DEFINE_LINUX(lseek) {
    (void)thread;

    if (!process)
        return SCRC(-EINVAL);

    int fd = (int)regs->arg1;
    int64_t offset = (int64_t)regs->arg2;
    int whence = (int)regs->arg3;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);

    vnode_t *vnode = process->fds[fd].vnode;
    if (!vnode)
        return SCRC(-EBADF);

    if (vnode->type == VNODE_TYPE_FIFO || vnode->type == VNODE_TYPE_SOCKET || vnode_is_console(vnode))
        return SCRC(-ESPIPE);

    int64_t new_offset;

    switch (whence) {
    case 0: // SEEK_SET
        new_offset = offset;
        break;

    case 1: // SEEK_CUR
        new_offset = (int64_t)process->fds[fd].offset + offset;
        break;

    case 2: // SEEK_END
        new_offset = (int64_t)vnode->size + offset;
        break;

    default:
        return SCRC(-EINVAL);
    }

    if (new_offset < 0)
        return SCRC(-EINVAL);

    process->fds[fd].offset = (uint64_t)new_offset;

    return SCRC(new_offset);
}

static bool select_fd_is_console(process_t* process, int fd) {
    vnode_t* vnode = process->fds[fd].vnode;
    return (!vnode && fd == 0) || vnode_is_console(vnode);
}

static bool select_fd_readable(process_t* process, int fd) {
    vnode_t* vnode = process->fds[fd].vnode;

    if (vnode && vnode->ops && vnode->ops->poll)
        return (vnode->ops->poll(vnode, POLLIN) & (POLLIN | POLLHUP | POLLERR)) != 0;

    if (select_fd_is_console(process, fd))
        return keyboard_readable();

    return true;
}

#define SELECT_POLL_SLICE_NS 10000000ULL // 10 ms

static int select_scan(process_t* process, int nfds, uint64_t readfds, uint64_t writefds,
                       uint64_t* ready_readfds, uint64_t* ready_writefds) {
    int ready_count = 0;
    *ready_readfds = 0;
    *ready_writefds = 0;

    for (int fd = 0; fd < nfds; fd++) {
        uint64_t mask = 1ULL << fd;

        if (!process->fds[fd].used)
            continue;

        if ((readfds & mask) && select_fd_readable(process, fd)) {
            *ready_readfds |= mask;
            ready_count++;
        }

        if (writefds & mask) {
            *ready_writefds |= mask;
            ready_count++;
        }
    }

    return ready_count;
}

SYSCALL_DEFINE_LINUX(pselect6) {
    (void)thread;

    if (!process)
        return SCRC(-EINVAL);

    int nfds = (int)regs->arg1;

    if (nfds < 0 || nfds > MAX_FILES_PER_PROCESS)
        return SCRC(-EINVAL);

    void* readfds_ptr = (void*)regs->arg2;
    void* writefds_ptr = (void*)regs->arg3;
    void* exceptfds_ptr = (void*)regs->arg4;
    const void* timeout_ptr = (const void*)regs->arg5;

    uint64_t readfds = 0;
    uint64_t writefds = 0;

    if (readfds_ptr && copy_from_user(process, &readfds, readfds_ptr, sizeof(readfds)) != 0)
        return SCRC(-EFAULT);

    if (writefds_ptr && copy_from_user(process, &writefds, writefds_ptr, sizeof(writefds)) != 0)
        return SCRC(-EFAULT);

    bool infinite = timeout_ptr == NULL;
    uint64_t deadline = 0;

    if (!infinite) {
        struct linux_timespec tmo;
        if (copy_from_user(process, &tmo, timeout_ptr, sizeof(tmo)) != 0)
            return SCRC(-EFAULT);

        if (tmo.tv_sec < 0 || tmo.tv_nsec < 0 || tmo.tv_nsec >= (int64_t)LINUX_NS_PER_SEC)
            return SCRC(-EINVAL);

        deadline = clock_get_ns_time() + LINUX_NS_PER_SEC * (uint64_t)tmo.tv_sec + (uint64_t)tmo.tv_nsec;
    }

    uint64_t ready_readfds, ready_writefds;
    int ready_count = select_scan(process, nfds, readfds, writefds, &ready_readfds, &ready_writefds);

    // nothing is ready: sleep in short slices until something is or the timeout runs out
    while (ready_count == 0) {
        uint64_t now = clock_get_ns_time();
        if (!infinite && now >= deadline)
            break;

        uint64_t wake = now + SELECT_POLL_SLICE_NS;
        if (!infinite && wake > deadline)
            wake = deadline;

        if (!scheduler_sleep_until(wake))
            return SCRC(-EINTR);

        ready_count = select_scan(process, nfds, readfds, writefds, &ready_readfds, &ready_writefds);
    }

    uint64_t ready_exceptfds = 0;

    if (readfds_ptr && copy_to_user(process, readfds_ptr, &ready_readfds, sizeof(ready_readfds)) != 0)
        return SCRC(-EFAULT);

    if (writefds_ptr && copy_to_user(process, writefds_ptr, &ready_writefds, sizeof(ready_writefds)) != 0)
        return SCRC(-EFAULT);

    if (exceptfds_ptr && copy_to_user(process, exceptfds_ptr, &ready_exceptfds, sizeof(ready_exceptfds)) != 0)
        return SCRC(-EFAULT);

    return SCRC(ready_count);
}

SYSCALL_DEFINE_LINUX(getcwd) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    void* ubuf = (void*)regs->arg1;
    size_t size = regs->arg2;

    if (!ubuf || size == 0) return SCRC(-EFAULT);

    size_t len = strlen(process->cwd) + 1;

    if (size < len)
        return SCRC(-ERANGE);

    if (copy_to_user(process, ubuf, process->cwd, len) != 0)
        return SCRC(-EFAULT);

    return SCRC(len);
}

SYSCALL_DEFINE_LINUX(fstat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;
    void* ustat = (void*)regs->arg2;

    if (!ustat) return SCRC(-EFAULT);

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        return SCRC(-EBADF);
    }

    struct stat kstat;
    memset(&kstat, 0, sizeof(kstat));

    if (fd == 0 || fd == 1 || fd == 2) {
        kstat.st_mode = 020000 | 0666;
        kstat.st_blksize = 1024;
    } else {
        vnode_t* vnode = process->fds[fd].vnode;
        if (!vnode) return SCRC(-EBADF);

        kstat.st_dev  = 1;
        kstat.st_ino  = (uint64_t)(uintptr_t)vnode;
        kstat.st_nlink = vnode_link_count(vnode);
        kstat.st_size = vnode->size;
        kstat.st_blksize = 4096;
        kstat.st_blocks = (vnode->size + 511) / 512;

        kstat.st_mode = linux_vnode_stat_mode(vnode);
        if (linux_vnode_has_no_size(vnode)) {
            kstat.st_size = 0;
            kstat.st_blocks = 0;
        }
        if (vnode_is_console(vnode))
            kstat.st_blksize = 1024;
    }

    if (copy_to_user(process, ustat, &kstat, sizeof(kstat)) != 0)
        return SCRC(-EFAULT);

    dprintk("Syscall", "fstat on fd %d mode=%p size=%p", fd, kstat.st_mode, kstat.st_size);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(open) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    const char* upath = (const char*)regs->arg1;
    int flags = regs->arg2;

    char path[VFS_PATH_MAX];
    if (!upath) return SCRC(-EFAULT);
    int plen = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (plen < 0) return SCRC(plen == -UACCESS_ENAMETOOLONG ? -ENAMETOOLONG : -EFAULT);

    int fd = -1;
    for (int i = 3; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) {
            fd = i;
            break;
        }
    }

    if (fd == -1) {
        return SCRC(-EMFILE);
    }

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, VFS_AT_FDCWD, path, resolved);
    if (res != 0) {
        return SCRC(res);
    }

    vnode_t* vnode = NULL;
    res = vfs_open(resolved, flags, &vnode);
    dprintk("Syscall", "Accessing through open %s (%s), code %d", path, resolved, res);
    if (res != 0) {
        return SCRC(res);
    }

    process->fds[fd].vnode = vnode;
    process->fds[fd].offset = (flags & O_APPEND) ? vnode->size : 0;
    process->fds[fd].flags = flags;
    process->fds[fd].used = true;
    fd_record_path(process, fd, resolved);
    fd_entry_ref(&process->fds[fd]);

    return SCRC(fd);
}

SYSCALL_DEFINE_LINUX(close) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int fd = regs->arg1;

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        return SCRC(-EBADF);
    }

    fd_entry_release(&process->fds[fd]);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(openat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int dfd = (int)regs->arg1;
    const char* upath = (const char*)regs->arg2;
    int flags = (int)regs->arg3;

    char path[VFS_PATH_MAX];
    int perr = copy_user_path(process, upath, path);
    if (perr) return SCRC(perr);

    int fd = -1;
    for (int i = 3; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) {
            fd = i;
            break;
        }
    }

    if (fd == -1) {
        return SCRC(-EMFILE);
    }

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dfd, path, resolved);
    if (res != 0) {
        return SCRC(res);
    }

    vnode_t* vnode = NULL;
    res = vfs_open(resolved, flags, &vnode);
    dprintk("Syscall", "Accessing through openat %s (%s), code %d", path, resolved, res);
    if (res != 0) {
        return SCRC(res);
    }

    process->fds[fd].vnode = vnode;
    process->fds[fd].offset = (flags & O_APPEND) ? vnode->size : 0;
    process->fds[fd].flags = flags;
    process->fds[fd].used = true;
    fd_record_path(process, fd, resolved);
    fd_entry_ref(&process->fds[fd]);

    return SCRC(fd);
}

SYSCALL_DEFINE_LINUX(poll) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    void* ufds = (void*)regs->arg1;
    uint64_t nfds = regs->arg2;

    if (nfds == 0) return SCRC(0);
    if (nfds > MAX_FILES_PER_PROCESS) return SCRC(-EINVAL);
    if (!ufds) return SCRC(-EFAULT);

    size_t bytes = (size_t)nfds * sizeof(struct pollfd);
    struct pollfd* fds = malloc(bytes);
    if (!fds) return SCRC(-ENOMEM);

    if (copy_from_user(process, fds, ufds, bytes) != 0) {
        free(fds);
        return SCRC(-EFAULT);
    }

    int timeout_ms = (int)regs->arg3;
    bool infinite = timeout_ms < 0;
    uint64_t deadline = infinite ? 0 : clock_get_ns_time() + (uint64_t)timeout_ms * 1000000ULL;
    int ready;

    // poll() must block until an fd is ready, the timeout expires or a signal arrives;
    // returning 0 right away makes callers like libxcb treat it as a timeout error
    for (;;) {
    ready = 0;
    for (size_t i = 0; i < nfds; i++) {
        fds[i].revents = 0;

        int fd = fds[i].fd;
        if (fd < 0) continue;

        if (fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
            fds[i].revents = POLLNVAL;
            ready++;
            continue;
        }

        vnode_t* pnode = process->fds[fd].vnode;
        if (pnode && pnode->ops && pnode->ops->poll) {
            fds[i].revents = pnode->ops->poll(pnode, fds[i].events);
            if (fds[i].revents) ready++;
            continue;
        }

        if (fds[i].events & POLLOUT) {
            fds[i].revents |= POLLOUT;
        }

        if (fds[i].events & POLLIN) {
            if (fd == 0) {
                fds[i].revents |= POLLIN;
            } else {
                vnode_t *vnode = process->fds[fd].vnode;

                if (vnode && vnode->size > process->fds[fd].offset)
                    fds[i].revents |= POLLIN;
            }
        }

        if (fds[i].revents)
            ready++;
    }

    if (ready > 0 || timeout_ms == 0) break;

    uint64_t now = clock_get_ns_time();
    if (!infinite && now >= deadline) break;

    uint64_t wake = now + SELECT_POLL_SLICE_NS;
    if (!infinite && wake > deadline) wake = deadline;

    if (!scheduler_sleep_until(wake)) {
        free(fds);
        return SCRC(-EINTR);
    }
    }

    int err = copy_to_user(process, ufds, fds, bytes);
    free(fds);
    if (err != 0) return SCRC(-EFAULT);

    return SCRC(ready);
}

SYSCALL_DEFINE_LINUX(arch_prctl) {
    (void)thread;

    uint64_t code = regs->arg1;
    uint64_t addr = regs->arg2;

    dprintk("Syscall", "Calling arch_ptrctl with code %d addr %p", code, addr);

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    switch (code) {
    case ARCH_SET_FS:
        if (addr && !user_range_ok(addr, 1)) return SCRC(-EPERM);
        write_msr(IA32_FS_BASE, addr);
        return SCRC(0);

    case ARCH_GET_FS: {
        uint64_t base = read_msr(IA32_FS_BASE);
        if (!addr || copy_to_user(process, (void*)addr, &base, sizeof(base)) != 0)
            return SCRC(-EFAULT);
        return SCRC(0);
    }

    case ARCH_SET_GS:
        if (addr && !user_range_ok(addr, 1)) return SCRC(-EPERM);
        write_msr(IA32_GS_BASE, addr);
        return SCRC(0);

    case ARCH_GET_GS: {
        uint64_t base = read_msr(IA32_GS_BASE);
        if (!addr || copy_to_user(process, (void*)addr, &base, sizeof(base)) != 0)
            return SCRC(-EFAULT);
        return SCRC(0);
    }

    default:
        return SCRC(-ENOSYS);
    }
#else
    (void)process; (void)code; (void)addr;
    return SCRC(0);
#endif
}

SYSCALL_DEFINE_LINUX(exit) {
    (void)process; (void)thread;
    thread_exit_status((int)((regs->arg1 & 0xff) << 8));
    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(exit_group) {
    (void)process; (void)thread;
    process_exit_group((int)((regs->arg1 & 0xff) << 8));
    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(stub_unimplemented) {
    (void)regs; (void)process; (void)thread;
    dprintk("Syscall", "fixme: syscall %d reached syscall_stub_unimplemented", regs->syscall_no);
    return SCRC(0);
}

static syscall_result_t check_access(process_t* process, int dirfd, const char* upathname, int mode) {
    if (!process) return SCRC(-EINVAL);

    char pathname[VFS_PATH_MAX];
    int perr = copy_user_path(process, upathname, pathname);
    if (perr) return SCRC(perr);

    dprintk("Syscall", "Accessing %s", pathname);

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dirfd, pathname, resolved);
    if (res != 0) {
        return SCRC(res);
    }

    vnode_t* vnode = NULL;
    res = vfs_open(resolved, 0, &vnode);
    if (res != 0) {
        return SCRC(res);
    }

    if (mode == F_OK) {
        return SCRC(0);
    }

    uint32_t st_mode = linux_vnode_stat_mode(vnode);

    if ((mode & R_OK) && !(st_mode & 0444)) return SCRC(-EACCES);
    if ((mode & W_OK) && !(st_mode & 0222)) return SCRC(-EACCES);
    if ((mode & X_OK) && !(st_mode & 0111)) return SCRC(-EACCES);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(access) {
    (void)thread;
    return check_access(process, VFS_AT_FDCWD, (const char*)regs->arg1, (int)regs->arg2);
}

SYSCALL_DEFINE_LINUX(faccessat) {
    (void)thread;
    return check_access(process, (int)regs->arg1, (const char*)regs->arg2, (int)regs->arg3);
}

SYSCALL_DEFINE_LINUX(newfstatat) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int dfd = (int)regs->arg1;
    const char* ufilename = (const char*)regs->arg2;
    void* ustatbuf = (void*)regs->arg3;
    int flag = (int)regs->arg4;

    (void)flag;

    if (!ustatbuf) return SCRC(-EFAULT);

    char filename[VFS_PATH_MAX];
    int perr = copy_user_path(process, ufilename, filename);
    if (perr) return SCRC(perr);

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, dfd, filename, resolved);
    if (res != 0) {
        return SCRC(res);
    }

    vnode_t* vnode = NULL;
    res = vfs_open(resolved, 0, &vnode);
    if (res != 0) {
        return SCRC(res);
    }

    struct stat kstat;
    memset(&kstat, 0, sizeof(kstat));
    kstat.st_dev  = 1;
    kstat.st_ino  = (uint64_t)(uintptr_t)vnode;
    kstat.st_nlink = vnode_link_count(vnode);
    kstat.st_size = vnode->size;
    kstat.st_blksize = 4096;
    kstat.st_blocks = (vnode->size + 511) / 512;

    kstat.st_mode = linux_vnode_stat_mode(vnode);
    if (linux_vnode_has_no_size(vnode)) {
        kstat.st_size = 0;
        kstat.st_blocks = 0;
    }

    if (copy_to_user(process, ustatbuf, &kstat, sizeof(kstat)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

#define GETDENTS_MAX_BUF (16 * 1024)

SYSCALL_DEFINE_LINUX(getdents64) {
    (void)thread;

    if (!process)
        return SCRC(-EINVAL);

    int fd = (int)regs->arg1;
    void* user_buf = (void*)regs->arg2;
    size_t count = (size_t)regs->arg3;

    if (!user_buf) return SCRC(-EFAULT);
    if (count == 0) return SCRC(0);
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used)
        return SCRC(-EBADF);

    vnode_t* dir = process->fds[fd].vnode;
    if (!dir) return SCRC(-EBADF);
    if (dir->type != VNODE_TYPE_DIR) return SCRC(-ENOTDIR);
    if (!dir->ops || !dir->ops->readdir) return SCRC(-ENOTDIR);

    if (count > GETDENTS_MAX_BUF) count = GETDENTS_MAX_BUF;

    uint8_t* kbuf = malloc(count);
    if (!kbuf) return SCRC(-ENOMEM);

    size_t written = 0;
    uint64_t index = process->fds[fd].offset;

    while (written < count) {
        vfs_dirent_t entry;

        int res = dir->ops->readdir(dir, index, &entry);

        if (res == -ENOENT)
            break;

        if (res < 0)
            break;

        size_t name_len = strlen(entry.name);

        size_t reclen =
            (sizeof(uint64_t) +
             sizeof(int64_t) +
             sizeof(uint16_t) +
             sizeof(uint8_t) +
             name_len + 1 + 7) & ~7ULL;

        if (reclen > count - written) break;

        struct linux_dirent64 *d = (struct linux_dirent64 *)(kbuf + written);

        d->d_ino = entry.ino;
        d->d_off = (int64_t)(index + 1);
        d->d_reclen = (unsigned short)reclen;
        d->d_type = entry.type;
        memcpy(d->d_name, entry.name, name_len);
        d->d_name[name_len] = '\0';

        size_t used =
            sizeof(uint64_t) +
            sizeof(int64_t) +
            sizeof(uint16_t) +
            sizeof(uint8_t) +
            name_len + 1;

        if (reclen > used) memset((uint8_t *)d + used, 0, reclen - used);

        written += reclen;
        index++;
    }

    if (written && copy_to_user(process, user_buf, kbuf, written) != 0) {
        free(kbuf);
        return SCRC(-EFAULT);
    }
    free(kbuf);

    process->fds[fd].offset = index;

    return SCRC((int)written);
}

SYSCALL_DEFINE_LINUX(set_tid_address) {
    if (!process) return SCRC(-EINVAL);

    thread->clear_child_tid = regs->arg1;

    return SCRC(thread->id);
}

#define GETRANDOM_MAX_BYTES (256 * 1024)

SYSCALL_DEFINE_LINUX(getrandom) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    void* ubuf = (void*)regs->arg1;
    size_t count = regs->arg2;

    if (count == 0) return SCRC(0);
    if (!ubuf) return SCRC(-EFAULT);
    if (count > GETRANDOM_MAX_BYTES) count = GETRANDOM_MAX_BYTES;

    uint8_t kbuf[256];
    size_t done = 0;

    while (done < count) {
        size_t chunk = count - done;
        if (chunk > sizeof(kbuf)) chunk = sizeof(kbuf);

        for (size_t i = 0; i < chunk; i++)
            kbuf[i] = (uint8_t)((done + i) ^ 0x5A);

        if (copy_to_user(process, (uint8_t*)ubuf + done, kbuf, chunk) != 0)
            return SCRC(done ? (int64_t)done : -EFAULT);

        done += chunk;
    }

    return SCRC(done);
}

SYSCALL_DEFINE_LINUX(getpgid) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(unix_process_group_get(process, (int)regs->arg1));
}

SYSCALL_DEFINE_LINUX(getpgrp) {
    (void)thread; (void)regs;
    if (!process) return SCRC(-EINVAL);
    return SCRC(process->pgid);
}

SYSCALL_DEFINE_LINUX(getsid) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(unix_process_session_get(process, (int)regs->arg1));
}

SYSCALL_DEFINE_LINUX(setpgid) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(unix_process_group_set(process, (int)regs->arg1, (int)regs->arg2));
}

SYSCALL_DEFINE_LINUX(setsid) {
    (void)thread; (void)regs;
    if (!process) return SCRC(-EINVAL);
    return SCRC(unix_process_session_create(process));
}

#define LINUX_REBOOT_CMD_RESTART   0x01234567
#define LINUX_REBOOT_CMD_POWER_OFF 0x4321FEDC

SYSCALL_DEFINE_LINUX(reboot) {
    (void)process; (void)thread;

    switch ((uint32_t)regs->arg3) {
    case LINUX_REBOOT_CMD_RESTART:
        arch_pm_do_reboot();
        return SCRC(0);
    case LINUX_REBOOT_CMD_POWER_OFF:
        return SCRC(arch_pm_do_shutdown() == 0 ? 0 : -ENOSYS);
    default:
        return SCRC(-EINVAL);
    }
}

SYSCALL_DEFINE_LINUX(ppoll) {
    if (!process) return SCRC(-EINVAL);

    const void* utmo = (const void*)regs->arg3;
    int timeout_ms = -1;

    if (utmo != NULL) {
        struct linux_timespec tmo;
        if (copy_from_user(process, &tmo, utmo, sizeof(tmo)) != 0)
            return SCRC(-EFAULT);

        if (tmo.tv_sec < 0 || tmo.tv_nsec < 0 || tmo.tv_nsec >= 1000000000L)
            return SCRC(-EINVAL);

        timeout_ms = (int)(tmo.tv_sec * 1000 + tmo.tv_nsec / 1000000);
    }

    syscall_regs_t poll_regs = *regs;
    poll_regs.arg3 = (uint64_t)(int64_t)timeout_ms;

    return syscall_linux_poll(&poll_regs, process, thread);
}

extern SYSCALL_DEFINE_LINUX(vfork);
extern SYSCALL_DEFINE_LINUX(fork);
extern SYSCALL_DEFINE_LINUX(clone);
extern SYSCALL_DEFINE_LINUX(clone3);
extern SYSCALL_DEFINE_LINUX(futex);
SYSCALL_DEFINE_LINUX(exit_group);
extern SYSCALL_DEFINE_LINUX(execve);
extern SYSCALL_DEFINE_LINUX(wait4);
extern SYSCALL_DEFINE_LINUX(waitid);
extern SYSCALL_DEFINE_LINUX(pause);
extern SYSCALL_DEFINE_LINUX(kill);
extern SYSCALL_DEFINE_LINUX(tkill);
extern SYSCALL_DEFINE_LINUX(tgkill);
extern SYSCALL_DEFINE_LINUX(rt_sigaction);
extern SYSCALL_DEFINE_LINUX(rt_sigprocmask);
extern SYSCALL_DEFINE_LINUX(rt_sigpending);
extern SYSCALL_DEFINE_LINUX(rt_sigreturn);
extern SYSCALL_DEFINE_LINUX(rt_sigsuspend);
extern SYSCALL_DEFINE_LINUX(sigaltstack);

extern SYSCALL_DEFINE_LINUX(gettid);
extern SYSCALL_DEFINE_LINUX(getpid);
extern SYSCALL_DEFINE_LINUX(getppid);

extern SYSCALL_DEFINE_LINUX(alarm);
extern SYSCALL_DEFINE_LINUX(getitimer);
extern SYSCALL_DEFINE_LINUX(setitimer);

extern SYSCALL_DEFINE_LINUX(brk);
extern SYSCALL_DEFINE_LINUX(mmap);
extern SYSCALL_DEFINE_LINUX(mprotect);
extern SYSCALL_DEFINE_LINUX(munmap);

extern SYSCALL_DEFINE_LINUX(read);
extern SYSCALL_DEFINE_LINUX(pread64);
extern SYSCALL_DEFINE_LINUX(write);
extern SYSCALL_DEFINE_LINUX(writev);
extern SYSCALL_DEFINE_LINUX(ioctl);
extern SYSCALL_DEFINE_LINUX(mount);
extern SYSCALL_DEFINE_LINUX(umount2);
extern SYSCALL_DEFINE_LINUX(mkdir);
extern SYSCALL_DEFINE_LINUX(mkdirat);
extern SYSCALL_DEFINE_LINUX(chdir);
extern SYSCALL_DEFINE_LINUX(fchdir);
extern SYSCALL_DEFINE_LINUX(prlimit64);
extern SYSCALL_DEFINE_LINUX(close_range);
extern SYSCALL_DEFINE_LINUX(pipe2);
extern SYSCALL_DEFINE_LINUX(pipe);
extern SYSCALL_DEFINE_LINUX(sync);

extern SYSCALL_DEFINE_LINUX(sethostname);
extern SYSCALL_DEFINE_LINUX(uname);
extern SYSCALL_DEFINE_LINUX(clock_gettime);
extern SYSCALL_DEFINE_LINUX(gettimeofday);
extern SYSCALL_DEFINE_LINUX(time);
extern SYSCALL_DEFINE_LINUX(nanosleep);
extern SYSCALL_DEFINE_LINUX(clock_nanosleep);
extern SYSCALL_DEFINE_LINUX(sysinfo);

extern SYSCALL_DEFINE_LINUX(dup);
extern SYSCALL_DEFINE_LINUX(dup2);
extern SYSCALL_DEFINE_LINUX(dup3);
extern SYSCALL_DEFINE_LINUX(fcntl);
extern SYSCALL_DEFINE_LINUX(unlinkat);
extern SYSCALL_DEFINE_LINUX(link);
extern SYSCALL_DEFINE_LINUX(linkat);
extern SYSCALL_DEFINE_LINUX(readlink);
extern SYSCALL_DEFINE_LINUX(readlinkat);
extern SYSCALL_DEFINE_LINUX(unlink);
extern SYSCALL_DEFINE_LINUX(rmdir);
extern SYSCALL_DEFINE_LINUX(epoll_create1);
extern SYSCALL_DEFINE_LINUX(epoll_ctl);
extern SYSCALL_DEFINE_LINUX(epoll_pwait);
extern SYSCALL_DEFINE_LINUX(timerfd_create);
extern SYSCALL_DEFINE_LINUX(timerfd_settime);
extern SYSCALL_DEFINE_LINUX(timerfd_gettime);
extern SYSCALL_DEFINE_LINUX(signalfd);
extern SYSCALL_DEFINE_LINUX(signalfd4);
extern SYSCALL_DEFINE_LINUX(statfs);
extern SYSCALL_DEFINE_LINUX(inotify_init);
extern SYSCALL_DEFINE_LINUX(inotify_init1);
extern SYSCALL_DEFINE_LINUX(inotify_add_watch);
extern SYSCALL_DEFINE_LINUX(inotify_rm_watch);
extern SYSCALL_DEFINE_LINUX(fstatfs);

extern SYSCALL_DEFINE_LINUX(socket);
extern SYSCALL_DEFINE_LINUX(socketpair);
extern SYSCALL_DEFINE_LINUX(bind);
extern SYSCALL_DEFINE_LINUX(listen);
extern SYSCALL_DEFINE_LINUX(connect);
extern SYSCALL_DEFINE_LINUX(accept);
extern SYSCALL_DEFINE_LINUX(accept4);
extern SYSCALL_DEFINE_LINUX(sendto);
extern SYSCALL_DEFINE_LINUX(recvfrom);
extern SYSCALL_DEFINE_LINUX(sendmsg);
extern SYSCALL_DEFINE_LINUX(recvmsg);
extern SYSCALL_DEFINE_LINUX(getsockopt);
extern SYSCALL_DEFINE_LINUX(setsockopt);
extern SYSCALL_DEFINE_LINUX(getsockname);
extern SYSCALL_DEFINE_LINUX(getpeername);
extern SYSCALL_DEFINE_LINUX(chmod);
extern SYSCALL_DEFINE_LINUX(fchmod);
extern SYSCALL_DEFINE_LINUX(fchmodat);
extern SYSCALL_DEFINE_LINUX(chown);
extern SYSCALL_DEFINE_LINUX(fchown);
extern SYSCALL_DEFINE_LINUX(fchownat);

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
static const syscall_fn_t syscall_linux_table[] = {
    [0]   = syscall_linux_read,
    [1]   = syscall_linux_write,
    [2]   = syscall_linux_open,
    [3]   = syscall_linux_close,
    [5]   = syscall_linux_fstat,
    [7]   = syscall_linux_poll,
    [8]   = syscall_linux_lseek,
    [9]   = syscall_linux_mmap,
    [10]  = syscall_linux_mprotect,
    [11]  = syscall_linux_munmap,
    [12]  = syscall_linux_brk,
    [13]  = syscall_linux_rt_sigaction,
    [14]  = syscall_linux_rt_sigprocmask,
    [16]  = syscall_linux_ioctl,
    [17]  = syscall_linux_pread64,
    [20]  = syscall_linux_writev,
    [21]  = syscall_linux_access,
    [22]  = syscall_linux_pipe,
    [34]  = syscall_linux_pause,
    [39]  = syscall_linux_getpid,
    [110] = syscall_linux_getppid,
    [36]  = syscall_linux_getitimer,
    [37]  = syscall_linux_alarm,
    [38]  = syscall_linux_setitimer,
    [41] = syscall_linux_socket,
    [42] = syscall_linux_connect,
    [43] = syscall_linux_accept,
    [44] = syscall_linux_sendto,
    [45] = syscall_linux_recvfrom,
    [46] = syscall_linux_sendmsg,
    [47] = syscall_linux_recvmsg,
    [51] = syscall_linux_getsockname,
    [52] = syscall_linux_getpeername,
    [54] = syscall_linux_setsockopt,
    [55] = syscall_linux_getsockopt,
    [90] = syscall_linux_chmod,
    [91] = syscall_linux_fchmod,
    [92] = syscall_linux_chown,
    [93] = syscall_linux_fchown,
    [94] = syscall_linux_chown,
    [260] = syscall_linux_fchownat,
    [268] = syscall_linux_fchmodat,
    [49] = syscall_linux_bind,
    [50] = syscall_linux_listen,
    [53] = syscall_linux_socketpair,
    [288] = syscall_linux_accept4,
    [62]  = syscall_linux_kill,
    [56]  = syscall_linux_clone,
    [57]  = syscall_linux_fork,
    [58]  = syscall_linux_vfork,
    [59]  = syscall_linux_execve,
    [60]  = syscall_linux_exit,
    [61]  = syscall_linux_wait4,
    [63]  = syscall_linux_uname,
    [32]  = syscall_linux_dup,
    [33]  = syscall_linux_dup2,
    [72]  = syscall_linux_fcntl,
    [79]  = syscall_linux_getcwd,
    [80]  = syscall_linux_chdir,
    [81]  = syscall_linux_fchdir,
    [83]  = syscall_linux_mkdir,
    [84]  = syscall_linux_rmdir,
    [86]  = syscall_linux_link,
    [87]  = syscall_linux_unlink,
    [89]  = syscall_linux_readlink,
    [109] = syscall_linux_setpgid,
    [111] = syscall_linux_getpgrp,
    [112] = syscall_linux_setsid,
    [121] = syscall_linux_getpgid,
    [124] = syscall_linux_getsid,
    [15]  = syscall_linux_rt_sigreturn,
    [127] = syscall_linux_rt_sigpending,
    [130] = syscall_linux_rt_sigsuspend,
    [131] = syscall_linux_sigaltstack,
    [102] = syscall_linux_stub_unimplemented, // that is indeed correct. let me explain.
                                              // this returns 0 and 0 means root
    [107] = syscall_linux_stub_unimplemented,
    [104] = syscall_linux_stub_unimplemented,
    [105] = syscall_linux_stub_unimplemented,
    [106] = syscall_linux_stub_unimplemented,
    [108] = syscall_linux_stub_unimplemented,
    [158] = syscall_linux_arch_prctl,
    [162] = syscall_linux_sync,
    [165] = syscall_linux_mount,
    [166] = syscall_linux_umount2,
    [169] = syscall_linux_reboot,
    [170] = syscall_linux_sethostname,
    [186] = syscall_linux_gettid,
    [200] = syscall_linux_tkill,
    [202] = syscall_linux_futex,
    [217] = syscall_linux_getdents64,
    [218] = syscall_linux_set_tid_address,
    [99]  = syscall_linux_sysinfo,
    [35]  = syscall_linux_nanosleep,
    [96]  = syscall_linux_gettimeofday,
    [201] = syscall_linux_time,
    [228] = syscall_linux_clock_gettime,
    [230] = syscall_linux_clock_nanosleep,
    [231] = syscall_linux_exit_group,
    [232] = syscall_linux_epoll_pwait,
    [233] = syscall_linux_epoll_ctl,
    [234] = syscall_linux_tgkill,
    [247] = syscall_linux_waitid,
    [257] = syscall_linux_openat,
    [258] = syscall_linux_mkdirat,
    [263] = syscall_linux_unlinkat,
    [265] = syscall_linux_linkat,
    [267] = syscall_linux_readlinkat,
    [262] = syscall_linux_newfstatat,
    [270] = syscall_linux_pselect6,
    [281] = syscall_linux_epoll_pwait,
    [282] = syscall_linux_signalfd,
    [289] = syscall_linux_signalfd4,
    [137] = syscall_linux_statfs,
    [253] = syscall_linux_inotify_init,
    [254] = syscall_linux_inotify_add_watch,
    [255] = syscall_linux_inotify_rm_watch,
    [294] = syscall_linux_inotify_init1,
    [138] = syscall_linux_fstatfs,
    [283] = syscall_linux_timerfd_create,
    [286] = syscall_linux_timerfd_settime,
    [287] = syscall_linux_timerfd_gettime,
    [291] = syscall_linux_epoll_create1,
    [292] = syscall_linux_dup3,
    [293] = syscall_linux_pipe2,
    [273] = syscall_linux_stub_unimplemented,
    [302] = syscall_linux_prlimit64,
    [318] = syscall_linux_getrandom,
    [435] = syscall_linux_clone3,
    [436] = syscall_linux_close_range
};

static syscall_regs_t syscall_linux_to_sregs(registers_t* regs) {
    return (syscall_regs_t){
        .syscall_no = regs->rax,
        .arg1 = regs->rdi, .arg2 = regs->rsi, .arg3 = regs->rdx,
        .arg4 = regs->r10, .arg5 = regs->r8, .arg6 = regs->r9
    };
};

static void syscall_set_return_val(int64_t val, registers_t* regs) {
    regs->rax_i = val;
}

SYSCALL_ABI_DEFINE(linux, syscall_linux_table, syscall_linux_to_sregs, syscall_set_return_val, -ENOSYS);

#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64 || ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
// the asm-generic numbering, shared by AArch64 and RISC-V
static const syscall_fn_t syscall_linux_table[] = {
    [17]  = syscall_linux_getcwd,
    [198] = syscall_linux_socket,
    [199] = syscall_linux_socketpair,
    [200] = syscall_linux_bind,
    [201] = syscall_linux_listen,
    [202] = syscall_linux_accept,
    [203] = syscall_linux_connect,
    [206] = syscall_linux_sendto,
    [207] = syscall_linux_recvfrom,
    [204] = syscall_linux_getsockname,
    [205] = syscall_linux_getpeername,
    [208] = syscall_linux_setsockopt,
    [209] = syscall_linux_getsockopt,
    [211] = syscall_linux_sendmsg,
    [212] = syscall_linux_recvmsg,
    [52]  = syscall_linux_fchmod,
    [53]  = syscall_linux_fchmodat,
    [54]  = syscall_linux_fchownat,
    [55]  = syscall_linux_fchown,
    [242] = syscall_linux_accept4,
    [23]  = syscall_linux_dup,
    [20]  = syscall_linux_epoll_create1,
    [21]  = syscall_linux_epoll_ctl,
    [22]  = syscall_linux_epoll_pwait,
    [26]  = syscall_linux_inotify_init1,
    [27]  = syscall_linux_inotify_add_watch,
    [28]  = syscall_linux_inotify_rm_watch,
    [43]  = syscall_linux_statfs,
    [44]  = syscall_linux_fstatfs,
    [74]  = syscall_linux_signalfd4,
    [85]  = syscall_linux_timerfd_create,
    [86]  = syscall_linux_timerfd_settime,
    [87]  = syscall_linux_timerfd_gettime,
    [24]  = syscall_linux_dup3,
    [25]  = syscall_linux_fcntl,
    [29]  = syscall_linux_ioctl,
    [34]  = syscall_linux_mkdirat,
    [35]  = syscall_linux_unlinkat,
    [37]  = syscall_linux_linkat,
    [78]  = syscall_linux_readlinkat,
    [39]  = syscall_linux_umount2,
    [40]  = syscall_linux_mount,
    [48]  = syscall_linux_faccessat,
    [49]  = syscall_linux_chdir,
    [50]  = syscall_linux_fchdir,
    [56]  = syscall_linux_openat,
    [57]  = syscall_linux_close,
    [59]  = syscall_linux_pipe2,
    [61]  = syscall_linux_getdents64,
    [62]  = syscall_linux_lseek,
    [63]  = syscall_linux_read,
    [64]  = syscall_linux_write,
    [66]  = syscall_linux_writev,
    [67]  = syscall_linux_pread64,
    [72]  = syscall_linux_pselect6,
    [79]  = syscall_linux_newfstatat,
    [80]  = syscall_linux_fstat,
    [81]  = syscall_linux_sync,
    [88]  = syscall_linux_stub_unimplemented,
    [93]  = syscall_linux_exit,
    [94]  = syscall_linux_exit_group,
    [95]  = syscall_linux_waitid,
    [96]  = syscall_linux_set_tid_address,
    [98]  = syscall_linux_futex,
    [73]  = syscall_linux_ppoll,
    [99]  = syscall_linux_stub_unimplemented,
    [174] = syscall_linux_stub_unimplemented,
    [175] = syscall_linux_stub_unimplemented,
    [176] = syscall_linux_stub_unimplemented,
    [177] = syscall_linux_stub_unimplemented,
    [144] = syscall_linux_stub_unimplemented,
    [146] = syscall_linux_stub_unimplemented,
    [101] = syscall_linux_nanosleep,
    [113] = syscall_linux_clock_gettime,
    [169] = syscall_linux_gettimeofday,
    [115] = syscall_linux_clock_nanosleep,
    [179] = syscall_linux_sysinfo,
    [154] = syscall_linux_setpgid,
    [155] = syscall_linux_getpgid,
    [156] = syscall_linux_getsid,
    [157] = syscall_linux_setsid,
    [129] = syscall_linux_kill,
    [130] = syscall_linux_tkill,
    [131] = syscall_linux_tgkill,
    [132] = syscall_linux_sigaltstack,
    [133] = syscall_linux_rt_sigsuspend,
    [134] = syscall_linux_rt_sigaction,
    [135] = syscall_linux_rt_sigprocmask,
    [136] = syscall_linux_rt_sigpending,
    [139] = syscall_linux_rt_sigreturn,
    [142] = syscall_linux_reboot,
    [160] = syscall_linux_uname,
    [161] = syscall_linux_sethostname,
    [172] = syscall_linux_getpid,
    [173] = syscall_linux_getppid,
    [102] = syscall_linux_getitimer,
    [103] = syscall_linux_setitimer,
    [178] = syscall_linux_gettid,
    [214] = syscall_linux_brk,
    [215] = syscall_linux_munmap,
    [220] = syscall_linux_clone,
    [221] = syscall_linux_execve,
    [222] = syscall_linux_mmap,
    [226] = syscall_linux_mprotect,
    [260] = syscall_linux_wait4,
    [261] = syscall_linux_prlimit64,
    [278] = syscall_linux_getrandom,
    [435] = syscall_linux_clone3,
    [436] = syscall_linux_close_range
};

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
static syscall_regs_t syscall_linux_to_sregs(registers_t* regs) {
    return (syscall_regs_t) {
        .syscall_no = regs->x[17], // a7

        .arg1 = regs->x[10], // a0
        .arg2 = regs->x[11], // a1
        .arg3 = regs->x[12], // a2
        .arg4 = regs->x[13], // a3
        .arg5 = regs->x[14], // a4
        .arg6 = regs->x[15], // a5
    };
}

static void syscall_set_return_val(int64_t val, registers_t* regs) {
    regs->x[10] = (uint64_t)val; // a0
}
#else
static syscall_regs_t syscall_linux_to_sregs(registers_t* regs) {
    return (syscall_regs_t) {
        .syscall_no = regs->x[8],
        .arg1 = regs->x[0], .arg2 = regs->x[1], .arg3 = regs->x[2],
        .arg4 = regs->x[3], .arg5 = regs->x[4], .arg6 = regs->x[5]
    };
}

static void syscall_set_return_val(int64_t val, registers_t* regs) {
    regs->x[0] = (uint64_t)val;
}
#endif

SYSCALL_ABI_DEFINE(linux, syscall_linux_table, syscall_linux_to_sregs, syscall_set_return_val, -ENOSYS);

#endif

#endif
