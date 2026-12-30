#include <arch/common.h>
#include <fs/pipe.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "internal.h"

bool vnode_is_unix_socket(const vnode_t* node) {
    return node && node->ops == &unix_socket_ops;
}

vnode_t* unix_socket_vnode(unix_socket_t* sock) {
    return &sock->vnode;
}

unix_socket_t* unix_socket_from_vnode(vnode_t* node) {
    return vnode_is_unix_socket(node) ? (unix_socket_t*)node : NULL;
}

unix_socket_t* unix_socket_create(void) {
    unix_socket_t* sock = calloc(1, sizeof(*sock));
    if (!sock) return NULL;

    sock->refs = 1;
    sock->state = UNIX_STATE_NEW;
    sock->vnode.ops = &unix_socket_ops;
    sock->vnode.type = VNODE_TYPE_SOCKET;
    sock->vnode.fs_private = sock;
    return sock;
}

void unix_socket_set_owner(unix_socket_t* sock, uint32_t pid) {
    sock->owner_pid = pid;
}

void unix_socket_apply_nonblock(unix_socket_t* sock) {
    pipe_set_nonblock(sock->rx, sock->nonblock);
    pipe_set_nonblock(sock->tx, sock->nonblock);
}

void unix_socket_set_nonblock(unix_socket_t* sock, bool nonblock) {
    unsigned long flags = unix_lock_irqsave();
    sock->nonblock = nonblock;
    unix_socket_apply_nonblock(sock);
    unix_unlock_irqrestore(flags);
}

void unix_socket_local_address(unix_socket_t* sock, unix_address_t* out) {
    *out = sock->local;
}

void unix_socket_peer_address(unix_socket_t* sock, unix_address_t* out) {
    *out = sock->peer;
}

uint32_t unix_socket_peer_pid(unix_socket_t* sock) {
    return sock->peer_pid;
}

bool unix_socket_is_datagram(const unix_socket_t* sock) {
    return sock->datagram;
}

void unix_socket_set_passcred(unix_socket_t* sock, bool enabled) {
    sock->passcred = enabled;
}

bool unix_socket_passcred(const unix_socket_t* sock) {
    return sock->passcred;
}

bool unix_socket_is_listening(unix_socket_t* sock) {
    return sock->state == UNIX_STATE_LISTENING;
}

bool unix_socket_is_connected(unix_socket_t* sock) {
    return sock->state == UNIX_STATE_CONNECTED;
}

static void release_pipe_end(vnode_t* end) {
    if (end) end->ops->release(end);
}

static void drop_pending_connections(unix_socket_t* sock) {
    for (int i = 0; i < sock->backlog_count; i++)
        unix_socket_put(sock->backlog[i]);
}

static void destroy(unix_socket_t* sock) {
    unsigned long flags = unix_lock_irqsave();
    unix_registry_remove(sock);
    unix_unlock_irqrestore(flags);

    drop_pending_connections(sock);
    if (sock->datagram) unix_dgram_destroy(sock);
    release_pipe_end(sock->rx);
    release_pipe_end(sock->tx);
    free(sock);
}

void unix_socket_put(unix_socket_t* sock) {
    if (__atomic_sub_fetch(&sock->refs, 1, __ATOMIC_ACQ_REL) == 0)
        destroy(sock);
}

static void socket_ref(vnode_t* node) {
    __atomic_add_fetch(&((unix_socket_t*)node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void socket_release(vnode_t* node) {
    unix_socket_put((unix_socket_t*)node);
}

static vnode_t* load_end(vnode_t** slot) {
    return __atomic_load_n(slot, __ATOMIC_ACQUIRE);
}

static int socket_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)offset;
    *bytes_read = 0;

    unix_socket_t* sock = (unix_socket_t*)node;
    if (sock->datagram) {
        unix_dgram_info_t info;
        int result = unix_dgram_receive(sock, buffer, size, &info, (unix_dgram_flags_t){ 0 });
        if (result < 0) return result;

        *bytes_read = result;
        return 0;
    }

    vnode_t* rx = load_end(&((unix_socket_t*)node)->rx);
    if (!rx) return -UNIX_ENOTCONN;
    return rx->ops->read(rx, buffer, size, 0, bytes_read);
}

static int socket_write(vnode_t* node, const void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_written) {
    (void)offset;
    *bytes_written = 0;

    unix_socket_t* sock = (unix_socket_t*)node;
    if (sock->datagram) {
        int result = unix_dgram_send(sock, NULL, buffer, size, (unix_dgram_flags_t){ 0 });
        if (result < 0) return result;

        *bytes_written = result;
        return 0;
    }

    vnode_t* tx = load_end(&((unix_socket_t*)node)->tx);
    if (!tx) return -UNIX_ENOTCONN;
    return tx->ops->write(tx, buffer, size, 0, bytes_written);
}

static short listener_poll(unix_socket_t* sock, short events) {
    unsigned long flags = unix_lock_irqsave();
    bool pending = sock->backlog_count > 0;
    unix_unlock_irqrestore(flags);

    return pending ? (events & UNIX_POLLIN) : 0;
}

static short connection_poll(vnode_t* rx, vnode_t* tx, short events) {
    short readable = rx->ops->poll(rx, events & UNIX_POLLIN);
    short writable = tx->ops->poll(tx, events & UNIX_POLLOUT);
    return (readable & (UNIX_POLLIN | UNIX_POLLHUP)) | (writable & (UNIX_POLLOUT | UNIX_POLLERR));
}

static short socket_poll(vnode_t* node, short events) {
    unix_socket_t* sock = (unix_socket_t*)node;
    if (sock->datagram) return unix_dgram_poll(sock, events);

    vnode_t* rx = load_end(&sock->rx);
    vnode_t* tx = load_end(&sock->tx);
    if (rx && tx) return connection_poll(rx, tx, events);

    return listener_poll(sock, events);
}

const vnode_ops_t unix_socket_ops = {
    .read = socket_read,
    .write = socket_write,
    .ref = socket_ref,
    .release = socket_release,
    .poll = socket_poll,
};
