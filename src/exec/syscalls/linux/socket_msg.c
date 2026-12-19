#include <config.h>

#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"
#include "socket.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define SOCKET_IO_MAX (1 * 1024 * 1024)
#define IOV_COUNT_MAX 1024

struct msghdr {
    void* msg_name;
    uint32_t msg_namelen;
    iovec_t* msg_iov;
    uint64_t msg_iovlen;
    void* msg_control;
    uint64_t msg_controllen;
    int msg_flags;
};

typedef struct {
    iovec_t* vec;
    uint64_t count;
    uint64_t total;
} iov_list_t;

static int total_iov_length(const iovec_t* vec, uint64_t count, uint64_t* total) {
    *total = 0;
    for (uint64_t i = 0; i < count; i++) {
        if (vec[i].iov_len > SOCKET_IO_MAX - *total) return -EINVAL;
        *total += vec[i].iov_len;
    }
    return 0;
}

static int iov_load(process_t* process, const struct msghdr* msg, iov_list_t* list) {
    if (msg->msg_iovlen > IOV_COUNT_MAX) return -EINVAL;

    list->count = msg->msg_iovlen;
    list->vec = malloc(list->count ? list->count * sizeof(iovec_t) : 1);
    if (!list->vec) return -ENOMEM;

    if (list->count && copy_from_user(process, list->vec, msg->msg_iov, list->count * sizeof(iovec_t)) != 0) {
        free(list->vec);
        return -EFAULT;
    }

    int err = total_iov_length(list->vec, list->count, &list->total);
    if (err) free(list->vec);
    return err;
}

static int iov_gather(process_t* process, const iov_list_t* list, uint8_t* kbuf) {
    uint64_t offset = 0;
    for (uint64_t i = 0; i < list->count; i++) {
        if (list->vec[i].iov_len == 0) continue;
        if (copy_from_user(process, kbuf + offset, list->vec[i].iov_base, list->vec[i].iov_len) != 0)
            return -EFAULT;
        offset += list->vec[i].iov_len;
    }
    return 0;
}

static int iov_scatter(process_t* process, const iov_list_t* list, const uint8_t* kbuf, uint64_t length) {
    uint64_t offset = 0;
    for (uint64_t i = 0; i < list->count && offset < length; i++) {
        uint64_t chunk = list->vec[i].iov_len;
        if (chunk > length - offset) chunk = length - offset;
        if (chunk && copy_to_user(process, list->vec[i].iov_base, kbuf + offset, chunk) != 0)
            return -EFAULT;
        offset += chunk;
    }
    return 0;
}

static int load_message(process_t* process, const void* umsg, struct msghdr* msg, iov_list_t* list) {
    if (!umsg || copy_from_user(process, msg, umsg, sizeof(*msg)) != 0) return -EFAULT;
    return iov_load(process, msg, list);
}

static int send_gathered(process_t* process, unix_socket_t* sock, const iov_list_t* list) {
    uint8_t* kbuf = malloc(list->total ? list->total : 1);
    if (!kbuf) return -ENOMEM;

    int err = iov_gather(process, list, kbuf);
    uint64_t sent = 0;
    if (!err) {
        vnode_t* node = unix_socket_vnode(sock);
        err = node->ops->write(node, kbuf, list->total, 0, &sent);
    }

    free(kbuf);
    return err ? err : (int)sent;
}

static int receive_scattered(process_t* process, unix_socket_t* sock, const iov_list_t* list) {
    uint8_t* kbuf = malloc(list->total ? list->total : 1);
    if (!kbuf) return -ENOMEM;

    vnode_t* node = unix_socket_vnode(sock);
    uint64_t received = 0;
    int err = node->ops->read(node, kbuf, list->total, 0, &received);
    if (!err) err = iov_scatter(process, list, kbuf, received);

    free(kbuf);
    return err ? err : (int)received;
}

SYSCALL_DEFINE_LINUX(sendmsg) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    struct msghdr msg;
    iov_list_t list;
    err = load_message(process, (const void*)regs->arg2, &msg, &list);
    if (err) return SCRC(err);

    if (msg.msg_controllen != 0) {
        free(list.vec);
        return SCRC(-EOPNOTSUPP);
    }

    err = send_gathered(process, sock, &list);
    free(list.vec);
    return SCRC(err);
}

SYSCALL_DEFINE_LINUX(recvmsg) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = 0;
    unix_socket_t* sock = socket_from_fd(process, (int)regs->arg1, &err);
    if (!sock) return SCRC(err);

    struct msghdr msg;
    iov_list_t list;
    err = load_message(process, (const void*)regs->arg2, &msg, &list);
    if (err) return SCRC(err);

    int received = receive_scattered(process, sock, &list);
    free(list.vec);
    if (received < 0) return SCRC(received);

    msg.msg_namelen = 0;
    msg.msg_controllen = 0;
    msg.msg_flags = 0;
    if (copy_to_user(process, (void*)regs->arg2, &msg, sizeof(msg)) != 0) return SCRC(-EFAULT);
    return SCRC(received);
}

#endif
