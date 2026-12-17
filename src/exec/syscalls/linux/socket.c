#include <config.h>

#include <fs/filesystem.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>
#include <exec/unix/socket.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define AF_UNIX     1
#define SOCK_STREAM 1

#define SOCK_NONBLOCK O_NONBLOCK
#define SOCK_CLOEXEC  O_CLOEXEC

#define SOCKET_IO_MAX (1 * 1024 * 1024)

struct sockaddr_un {
    uint16_t sun_family;
    char sun_path[UNIX_PATH_MAX];
};

static int fd_install(process_t* process, vnode_t* node, int flags) {
    for (int fd = 0; fd < MAX_FILES_PER_PROCESS; fd++) {
        file_desc_t* slot = &process->fds[fd];
        if (slot->used) continue;

        slot->vnode = node;
        slot->offset = 0;
        slot->flags = O_RDWR | (flags & SOCK_CLOEXEC);
        slot->path[0] = '\0';
        slot->used = true;
        return fd;
    }
    return -EMFILE;
}

static int install_or_put(process_t* process, unix_socket_t* sock, int flags) {
    int fd = fd_install(process, unix_socket_vnode(sock), flags);
    if (fd < 0) unix_socket_put(sock);
    return fd;
}

static unix_socket_t* socket_from_fd(process_t* process, int fd, int* error) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        *error = -EBADF;
        return NULL;
    }

    unix_socket_t* sock = unix_socket_from_vnode(process->fds[fd].vnode);
    if (!sock) *error = -ENOTSOCK;
    return sock;
}

static int read_unix_path(process_t* process, const void* uaddr, uint64_t len, char* out) {
    if (len <= sizeof(uint16_t) || len > sizeof(struct sockaddr_un)) return -EINVAL;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    if (!uaddr || copy_from_user(process, &addr, uaddr, len) != 0) return -EFAULT;
    if (addr.sun_family != AF_UNIX) return -EAFNOSUPPORT;
    if (addr.sun_path[0] == '\0') return -EINVAL;

    memcpy(out, addr.sun_path, UNIX_PATH_MAX);
    out[UNIX_PATH_MAX - 1] = '\0';
    return 0;
}

static int write_peer_addr(process_t* process, void* uaddr, void* ulen) {
    if (!uaddr || !ulen) return 0;

    uint32_t capacity;
    if (copy_from_user(process, &capacity, ulen, sizeof(capacity)) != 0) return -EFAULT;

    uint16_t family = AF_UNIX;
    uint32_t written = sizeof(family);
    if (capacity >= written && copy_to_user(process, uaddr, &family, sizeof(family)) != 0) return -EFAULT;
    if (copy_to_user(process, ulen, &written, sizeof(written)) != 0) return -EFAULT;
    return 0;
}

static bool flags_supported(int flags) {
    return (flags & ~SOCK_CLOEXEC) == 0;
}

SYSCALL_DEFINE_LINUX(socket) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int type = (int)regs->arg2;
    if ((int)regs->arg1 != AF_UNIX) return SCRC(-EAFNOSUPPORT);
    if ((type & 0xf) != SOCK_STREAM) return SCRC(-ESOCKTNOSUPPORT);
    if (!flags_supported(type & ~0xf)) return SCRC(-EINVAL);
    if ((int)regs->arg3 != 0) return SCRC(-EPROTONOSUPPORT);

    unix_socket_t* sock = unix_socket_create();
    if (!sock) return SCRC(-ENOMEM);

    return SCRC(install_or_put(process, sock, type));
}

static int install_pair(process_t* process, unix_socket_t* first, unix_socket_t* second, int flags, int* fds) {
    fds[0] = install_or_put(process, first, flags);
    if (fds[0] < 0) {
        unix_socket_put(second);
        return fds[0];
    }

    fds[1] = install_or_put(process, second, flags);
    if (fds[1] < 0) {
        fd_entry_release(&process->fds[fds[0]]);
        return fds[1];
    }
    return 0;
}

SYSCALL_DEFINE_LINUX(socketpair) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int type = (int)regs->arg2;
    int* usockets = (int*)regs->arg4;
    if ((int)regs->arg1 != AF_UNIX) return SCRC(-EAFNOSUPPORT);
    if ((type & 0xf) != SOCK_STREAM) return SCRC(-ESOCKTNOSUPPORT);
    if (!flags_supported(type & ~0xf)) return SCRC(-EINVAL);
    if (!usockets || !user_range_ok((uint64_t)usockets, 2 * sizeof(int))) return SCRC(-EFAULT);

    unix_socket_t* first;
    unix_socket_t* second;
    int err = unix_socket_pair(&first, &second);
    if (err) return SCRC(err);

    int fds[2];
    err = install_pair(process, first, second, type, fds);
    if (err) return SCRC(err);

    if (copy_to_user(process, usockets, fds, sizeof(fds)) != 0) {
        fd_entry_release(&process->fds[fds[0]]);
        fd_entry_release(&process->fds[fds[1]]);
        return SCRC(-EFAULT);
    }
    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(bind) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    char path[UNIX_PATH_MAX];
    err = read_unix_path(process, (const void*)regs->arg2, regs->arg3, path);
    if (err) return SCRC(err);

    return SCRC(unix_socket_bind(sock, path));
}

SYSCALL_DEFINE_LINUX(listen) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    return SCRC(unix_socket_listen(sock, (int)regs->arg2));
}

SYSCALL_DEFINE_LINUX(connect) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    char path[UNIX_PATH_MAX];
    err = read_unix_path(process, (const void*)regs->arg2, regs->arg3, path);
    if (err) return SCRC(err);

    return SCRC(unix_socket_connect(sock, path));
}

static int do_accept(process_t* process, syscall_regs_t* regs, int flags) {
    if (!flags_supported(flags)) return -EINVAL;

    int err = 0;
    unix_socket_t* listener = socket_from_fd(process, (int)regs->arg1, &err);
    if (!listener) return err;

    unix_socket_t* accepted;
    err = unix_socket_accept(listener, &accepted);
    if (err) return err;

    err = write_peer_addr(process, (void*)regs->arg2, (void*)regs->arg3);
    if (err) {
        unix_socket_put(accepted);
        return err;
    }
    return install_or_put(process, accepted, flags);
}

SYSCALL_DEFINE_LINUX(accept) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_accept(process, regs, 0));
}

SYSCALL_DEFINE_LINUX(accept4) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(do_accept(process, regs, (int)regs->arg4));
}

static void* io_buffer(uint64_t len) {
    return len > SOCKET_IO_MAX ? NULL : malloc(len ? len : 1);
}

SYSCALL_DEFINE_LINUX(sendto) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    uint64_t len = regs->arg3;
    void* kbuf = io_buffer(len);
    if (!kbuf) return SCRC(-ENOMEM);

    if (copy_from_user(process, kbuf, (const void*)regs->arg2, len) != 0) {
        free(kbuf);
        return SCRC(-EFAULT);
    }

    vnode_t* node = unix_socket_vnode(sock);
    uint64_t sent = 0;
    err = node->ops->write(node, kbuf, len, 0, &sent);
    free(kbuf);
    return SCRC(err ? err : (int64_t)sent);
}

SYSCALL_DEFINE_LINUX(recvfrom) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    uint64_t len = regs->arg3;
    void* kbuf = io_buffer(len);
    if (!kbuf) return SCRC(-ENOMEM);

    vnode_t* node = unix_socket_vnode(sock);
    uint64_t received = 0;
    err = node->ops->read(node, kbuf, len, 0, &received);

    if (!err && copy_to_user(process, (void*)regs->arg2, kbuf, received) != 0)
        err = -EFAULT;

    free(kbuf);
    return SCRC(err ? err : (int64_t)received);
}

#endif
