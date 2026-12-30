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
#define CONTROL_MAX   1024

#define SOL_SOCKET      1
#define SCM_CREDENTIALS 2
#define CMSG_ALIGNMENT  8

struct cmsghdr {
    uint64_t cmsg_len;
    int cmsg_level;
    int cmsg_type;
};

struct credentials_cmsg {
    struct cmsghdr header;
    int32_t pid;
    uint32_t uid;
    uint32_t gid;
    uint32_t padding;
};

#define CREDENTIALS_CMSG_LEN (sizeof(struct cmsghdr) + 3 * sizeof(uint32_t))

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

static int check_control(const uint8_t* control, uint64_t length) {
    uint64_t offset = 0;
    while (offset + sizeof(struct cmsghdr) <= length) {
        struct cmsghdr header;
        memcpy(&header, control + offset, sizeof(header));

        if (header.cmsg_len < sizeof(header) || header.cmsg_len > length - offset) return -EINVAL;
        if (header.cmsg_level != SOL_SOCKET || header.cmsg_type != SCM_CREDENTIALS) return -EOPNOTSUPP;

        offset += (header.cmsg_len + CMSG_ALIGNMENT - 1) & ~(uint64_t)(CMSG_ALIGNMENT - 1);
    }
    return 0;
}

static int check_user_control(process_t* process, const struct msghdr* msg) {
    if (msg->msg_controllen == 0) return 0;
    if (msg->msg_controllen > CONTROL_MAX) return -EINVAL;

    uint8_t control[CONTROL_MAX];
    if (copy_from_user(process, control, msg->msg_control, msg->msg_controllen) != 0) return -EFAULT;

    return check_control(control, msg->msg_controllen);
}

static int send_datagram(process_t* process, unix_socket_t* sock, const struct msghdr* msg,
                         const iov_list_t* list, int msg_flags) {
    unix_address_t destination;
    if (msg->msg_name) {
        int err = read_unix_address(process, msg->msg_name, msg->msg_namelen, &destination);
        if (err) return err;
    }

    uint8_t* kbuf = malloc(list->total ? list->total : 1);
    if (!kbuf) return -ENOMEM;

    int result = iov_gather(process, list, kbuf);
    if (!result)
        result = unix_dgram_send(sock, msg->msg_name ? &destination : NULL, kbuf, list->total,
                                 dgram_flags(msg_flags));

    free(kbuf);
    return result;
}

static int store_credentials(process_t* process, struct msghdr* msg, uint32_t sender_pid) {
    if (!msg->msg_control || msg->msg_controllen < CREDENTIALS_CMSG_LEN) {
        msg->msg_controllen = 0;
        msg->msg_flags |= MSG_CTRUNC;
        return 0;
    }

    struct credentials_cmsg cmsg = {
        .header = { CREDENTIALS_CMSG_LEN, SOL_SOCKET, SCM_CREDENTIALS },
        .pid = (int32_t)sender_pid,
    };

    if (msg->msg_controllen > sizeof(cmsg)) msg->msg_controllen = sizeof(cmsg);
    return copy_to_user(process, msg->msg_control, &cmsg, msg->msg_controllen) != 0 ? -EFAULT : 0;
}

static int store_sender(process_t* process, struct msghdr* umsg, const struct msghdr* msg,
                        const unix_address_t* sender) {
    if (msg->msg_name)
        return write_unix_address(process, sender, msg->msg_name, &umsg->msg_namelen);

    uint32_t empty = 0;
    return copy_to_user(process, &umsg->msg_namelen, &empty, sizeof(empty)) != 0 ? -EFAULT : 0;
}

static int store_message_header(process_t* process, struct msghdr* umsg, struct msghdr* msg,
                                unix_socket_t* sock, const unix_dgram_info_t* info) {
    if (unix_socket_passcred(sock)) {
        int err = store_credentials(process, msg, info->sender_pid);
        if (err) return err;
    } else {
        msg->msg_controllen = 0;
    }

    int err = store_sender(process, umsg, msg, &info->sender);
    if (err) return err;

    if (copy_to_user(process, &umsg->msg_controllen, &msg->msg_controllen, sizeof(msg->msg_controllen)) != 0)
        return -EFAULT;
    return copy_to_user(process, &umsg->msg_flags, &msg->msg_flags, sizeof(msg->msg_flags)) != 0 ? -EFAULT : 0;
}

static int receive_datagram(process_t* process, unix_socket_t* sock, struct msghdr* umsg,
                            struct msghdr* msg, const iov_list_t* list, int msg_flags) {
    uint8_t* kbuf = malloc(list->total ? list->total : 1);
    if (!kbuf) return -ENOMEM;

    unix_dgram_info_t info;
    int copied = unix_dgram_receive(sock, kbuf, list->total, &info, dgram_flags(msg_flags));
    int result = copied < 0 ? copied : iov_scatter(process, list, kbuf, copied);
    free(kbuf);
    if (result) return result;

    msg->msg_flags = info.length > (uint64_t)copied ? MSG_TRUNC : 0;
    result = store_message_header(process, umsg, msg, sock, &info);
    if (result) return result;

    return msg_flags & MSG_TRUNC ? (int)info.length : copied;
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

    err = check_user_control(process, &msg);
    if (!err)
        err = unix_socket_is_datagram(sock)
            ? send_datagram(process, sock, &msg, &list, (int)regs->arg3)
            : send_gathered(process, sock, &list);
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

    if (unix_socket_is_datagram(sock)) {
        int result = receive_datagram(process, sock, (struct msghdr*)regs->arg2, &msg, &list,
                                      (int)regs->arg3);
        free(list.vec);
        return SCRC(result);
    }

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
