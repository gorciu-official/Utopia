#include <config.h>

#include <fs/filesystem.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>
#include <exec/unix/socket.h>
#include <exec/unix/inet.h>

#include "../common.h"
#include "common.h"
#include "socket.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define AF_UNIX     1
#define AF_INET     2
#define SOCK_STREAM 1
#define SOCK_DGRAM  2
#define IPPROTO_UDP 17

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
        slot->flags = O_RDWR | (flags & (SOCK_CLOEXEC | SOCK_NONBLOCK));
        slot->path[0] = '\0';
        slot->used = true;
        return fd;
    }
    return -EMFILE;
}

static int install_or_put(process_t* process, unix_socket_t* sock, int flags) {
    int fd = fd_install(process, unix_socket_vnode(sock), flags);
    if (fd < 0) unix_socket_put(sock);
    else unix_socket_set_nonblock(sock, flags & SOCK_NONBLOCK);
    return fd;
}

unix_socket_t* socket_from_fd(process_t* process, int fd, int* error) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) {
        *error = -EBADF;
        return NULL;
    }

    unix_socket_t* sock = unix_socket_from_vnode(process->fds[fd].vnode);
    if (!sock) *error = -ENOTSOCK;
    return sock;
}

int read_unix_address(process_t* process, const void* uaddr, uint64_t len, unix_address_t* out) {
    if (len <= sizeof(uint16_t) || len > sizeof(struct sockaddr_un)) return -EINVAL;

    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    if (!uaddr || copy_from_user(process, &addr, uaddr, len) != 0) return -EFAULT;
    if (addr.sun_family != AF_UNIX) return -EAFNOSUPPORT;

    uint64_t path_len = len - sizeof(uint16_t);
    memset(out, 0, sizeof(*out));
    out->abstract = addr.sun_path[0] == '\0';

    if (out->abstract) {
        if (path_len < 2) return -EINVAL;
        out->length = path_len - 1;
        memcpy(out->name, addr.sun_path + 1, out->length);
        return 0;
    }

    while (out->length < path_len && addr.sun_path[out->length] != '\0')
        out->length++;
    memcpy(out->name, addr.sun_path, out->length);
    return 0;
}

static uint32_t encode_unix_address(const unix_address_t* address, struct sockaddr_un* out) {
    memset(out, 0, sizeof(*out));
    out->sun_family = AF_UNIX;
    if (address->length == 0) return sizeof(uint16_t);

    uint32_t offset = address->abstract ? 1 : 0;
    memcpy(out->sun_path + offset, address->name, address->length);
    return sizeof(uint16_t) + offset + address->length + (address->abstract ? 0 : 1);
}

int write_unix_address(process_t* process, const unix_address_t* address, void* uaddr, void* ulen) {
    if (!uaddr || !ulen) return 0;

    uint32_t capacity;
    if (copy_from_user(process, &capacity, ulen, sizeof(capacity)) != 0) return -EFAULT;

    struct sockaddr_un encoded;
    uint32_t total = encode_unix_address(address, &encoded);
    uint32_t copied = total < capacity ? total : capacity;

    if (copied && copy_to_user(process, uaddr, &encoded, copied) != 0) return -EFAULT;
    if (copy_to_user(process, ulen, &total, sizeof(total)) != 0) return -EFAULT;
    return 0;
}

static bool flags_supported(int flags) {
    return (flags & ~(SOCK_CLOEXEC | SOCK_NONBLOCK)) == 0;
}

static bool unix_type_supported(int type) {
    return (type & 0xf) == SOCK_STREAM || (type & 0xf) == SOCK_DGRAM;
}

static int create_inet_socket(process_t* process, int type, int protocol) {
    if ((type & 0xf) != SOCK_DGRAM) return -ESOCKTNOSUPPORT;
    if (!flags_supported(type & ~0xf)) return -EINVAL;
    if (protocol != 0 && protocol != IPPROTO_UDP) return -EPROTONOSUPPORT;

    vnode_t* node = inet_stub_socket_create();
    if (!node) return -ENOMEM;

    int fd = fd_install(process, node, type);
    if (fd < 0) node->ops->release(node);
    return fd;
}

SYSCALL_DEFINE_LINUX(socket) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int type = (int)regs->arg2;
    if ((int)regs->arg1 == AF_INET)
        return SCRC(create_inet_socket(process, type, (int)regs->arg3));
    if ((int)regs->arg1 != AF_UNIX) return SCRC(-EAFNOSUPPORT);
    if (!unix_type_supported(type)) return SCRC(-ESOCKTNOSUPPORT);
    if (!flags_supported(type & ~0xf)) return SCRC(-EINVAL);
    if ((int)regs->arg3 != 0) return SCRC(-EPROTONOSUPPORT);

    unix_socket_t* sock = (type & 0xf) == SOCK_DGRAM ? unix_dgram_create() : unix_socket_create();
    if (!sock) return SCRC(-ENOMEM);
    unix_socket_set_owner(sock, process->pid);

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
    if (!unix_type_supported(type)) return SCRC(-ESOCKTNOSUPPORT);
    if (!flags_supported(type & ~0xf)) return SCRC(-EINVAL);
    if (!usockets || !user_range_ok((uint64_t)usockets, 2 * sizeof(int))) return SCRC(-EFAULT);

    unix_socket_t* first;
    unix_socket_t* second;
    int err = (type & 0xf) == SOCK_DGRAM
        ? unix_dgram_pair(&first, &second, process->pid)
        : unix_socket_pair(&first, &second, process->pid);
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

    unix_address_t address;
    err = read_unix_address(process, (const void*)regs->arg2, regs->arg3, &address);
    if (err) return SCRC(err);

    return SCRC(unix_socket_bind(sock, &address));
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

    unix_address_t address;
    err = read_unix_address(process, (const void*)regs->arg2, regs->arg3, &address);
    if (err) return SCRC(err);

    if (unix_socket_is_datagram(sock))
        return SCRC(unix_dgram_connect(sock, &address));

    return SCRC(unix_socket_connect(sock, &address));
}

static int do_accept(process_t* process, syscall_regs_t* regs, int flags) {
    if (!flags_supported(flags)) return -EINVAL;

    int err = 0;
    unix_socket_t* listener = socket_from_fd(process, (int)regs->arg1, &err);
    if (!listener) return err;

    unix_socket_t* accepted;
    err = unix_socket_accept(listener, &accepted);
    if (err) return err;

    unix_address_t peer;
    unix_socket_peer_address(accepted, &peer);
    err = write_unix_address(process, &peer, (void*)regs->arg2, (void*)regs->arg3);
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

static int send_datagram_to(process_t* process, unix_socket_t* sock, const syscall_regs_t* regs,
                            const void* data) {
    unix_address_t destination;
    if (regs->arg5) {
        int err = read_unix_address(process, (const void*)regs->arg5, regs->arg6, &destination);
        if (err) return err;
    }

    return unix_dgram_send(sock, regs->arg5 ? &destination : NULL, data, regs->arg3,
                           dgram_flags((int)regs->arg4));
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

    if (unix_socket_is_datagram(sock)) {
        int result = send_datagram_to(process, sock, regs, kbuf);
        free(kbuf);
        return SCRC(result);
    }

    vnode_t* node = unix_socket_vnode(sock);
    uint64_t sent = 0;
    err = node->ops->write(node, kbuf, len, 0, &sent);
    free(kbuf);
    return SCRC(err ? err : (int64_t)sent);
}

static int receive_datagram_from(process_t* process, unix_socket_t* sock, const syscall_regs_t* regs,
                                 void* kbuf) {
    int msg_flags = (int)regs->arg4;
    unix_dgram_info_t info;
    int copied = unix_dgram_receive(sock, kbuf, regs->arg3, &info, dgram_flags(msg_flags));
    if (copied < 0) return copied;

    if (copy_to_user(process, (void*)regs->arg2, kbuf, copied) != 0) return -EFAULT;
    int err = write_unix_address(process, &info.sender, (void*)regs->arg5, (void*)regs->arg6);
    if (err) return err;

    return msg_flags & MSG_TRUNC ? (int)info.length : copied;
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

    if (unix_socket_is_datagram(sock)) {
        int result = receive_datagram_from(process, sock, regs, kbuf);
        free(kbuf);
        return SCRC(result);
    }

    vnode_t* node = unix_socket_vnode(sock);
    uint64_t received = 0;
    err = node->ops->read(node, kbuf, len, 0, &received);

    if (!err && copy_to_user(process, (void*)regs->arg2, kbuf, received) != 0)
        err = -EFAULT;

    free(kbuf);
    return SCRC(err ? err : (int64_t)received);
}

#endif
