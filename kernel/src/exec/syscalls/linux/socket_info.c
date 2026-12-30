#include <config.h>

#include <mm/user.h>

#include "../common.h"
#include "common.h"
#include "socket.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define SOL_SOCKET    1
#define SO_REUSEADDR  2
#define SO_TYPE       3
#define SO_ERROR      4
#define SO_SNDBUF     7
#define SO_RCVBUF     8
#define SO_KEEPALIVE  9
#define SO_LINGER     13
#define SO_REUSEPORT  15
#define SO_PASSCRED   16
#define SO_PEERCRED   17
#define SO_ACCEPTCONN 30

#define SOCK_STREAM_TYPE 1
#define SOCK_DGRAM_TYPE  2
#define SOCKET_BUFFER_SIZE 212992

struct ucred {
    int32_t pid;
    uint32_t uid;
    uint32_t gid;
};

static int store_option(process_t* process, void* uval, void* ulen, const void* value, uint32_t size) {
    uint32_t capacity;
    if (!uval || !ulen || copy_from_user(process, &capacity, ulen, sizeof(capacity)) != 0)
        return -EFAULT;

    uint32_t copied = size < capacity ? size : capacity;
    if (copied && copy_to_user(process, uval, value, copied) != 0) return -EFAULT;
    if (copy_to_user(process, ulen, &copied, sizeof(copied)) != 0) return -EFAULT;
    return 0;
}

static int store_int_option(process_t* process, void* uval, void* ulen, int value) {
    return store_option(process, uval, ulen, &value, sizeof(value));
}

static int get_socket_option(process_t* process, unix_socket_t* sock, int optname, void* uval, void* ulen) {
    switch (optname) {
    case SO_TYPE:
        return store_int_option(process, uval, ulen,
                                unix_socket_is_datagram(sock) ? SOCK_DGRAM_TYPE : SOCK_STREAM_TYPE);
    case SO_PASSCRED:   return store_int_option(process, uval, ulen, unix_socket_passcred(sock));
    case SO_ERROR:      return store_int_option(process, uval, ulen, 0);
    case SO_SNDBUF:
    case SO_RCVBUF:     return store_int_option(process, uval, ulen, SOCKET_BUFFER_SIZE);
    case SO_ACCEPTCONN: return store_int_option(process, uval, ulen, unix_socket_is_listening(sock));
    case SO_PEERCRED: {
        struct ucred cred = { .pid = (int32_t)unix_socket_peer_pid(sock) };
        return store_option(process, uval, ulen, &cred, sizeof(cred));
    }
    default:
        return -ENOPROTOOPT;
    }
}

static bool is_accepted_option(int optname) {
    return optname == SO_REUSEADDR || optname == SO_KEEPALIVE || optname == SO_LINGER
        || optname == SO_SNDBUF || optname == SO_RCVBUF || optname == SO_REUSEPORT;
}

static int set_passcred(process_t* process, unix_socket_t* sock, const void* uval, uint32_t length) {
    int enabled;
    if (length < sizeof(enabled)) return -EINVAL;
    if (copy_from_user(process, &enabled, uval, sizeof(enabled)) != 0) return -EFAULT;

    unix_socket_set_passcred(sock, enabled);
    return 0;
}

SYSCALL_DEFINE_LINUX(getsockopt) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);
    if ((int)regs->arg2 != SOL_SOCKET) return SCRC(-ENOPROTOOPT);

    return SCRC(get_socket_option(process, sock, (int)regs->arg3, (void*)regs->arg4, (void*)regs->arg5));
}

SYSCALL_DEFINE_LINUX(setsockopt) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);
    if ((int)regs->arg2 == SOL_SOCKET && (int)regs->arg3 == SO_PASSCRED)
        return SCRC(set_passcred(process, sock, (const void*)regs->arg4, (uint32_t)regs->arg5));
    if ((int)regs->arg2 != SOL_SOCKET || !is_accepted_option((int)regs->arg3))
        return SCRC(-ENOPROTOOPT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(getsockname) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    unix_address_t address;
    unix_socket_local_address(sock, &address);
    return SCRC(write_unix_address(process, &address, (void*)regs->arg2, (void*)regs->arg3));
}

SYSCALL_DEFINE_LINUX(getpeername) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    if (!unix_socket_is_connected(sock)) return SCRC(-ENOTCONN);

    unix_address_t address;
    unix_socket_peer_address(sock, &address);
    return SCRC(write_unix_address(process, &address, (void*)regs->arg2, (void*)regs->arg3));
}

#endif
