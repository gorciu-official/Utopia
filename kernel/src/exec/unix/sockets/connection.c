#include <arch/common.h>
#include <fs/pipe.h>
#include <lib/string.h>

#include "internal.h"

typedef struct {
    vnode_t* first_rx;
    vnode_t* first_tx;
    vnode_t* second_rx;
    vnode_t* second_tx;
} wiring_t;

static void release_end(vnode_t* end) {
    end->ops->release(end);
}

static int wiring_create(wiring_t* wiring) {
    vnode_t* forward_rx;
    vnode_t* forward_tx;
    vnode_t* backward_rx;
    vnode_t* backward_tx;

    if (pipe_create(&forward_rx, &forward_tx, false) != 0) return -UNIX_ENOMEM;

    if (pipe_create(&backward_rx, &backward_tx, false) != 0) {
        release_end(forward_rx);
        release_end(forward_tx);
        return -UNIX_ENOMEM;
    }

    *wiring = (wiring_t){
        .first_rx = backward_rx, .first_tx = forward_tx,
        .second_rx = forward_rx, .second_tx = backward_tx,
    };
    return 0;
}

static void wiring_destroy_first(wiring_t* wiring) {
    release_end(wiring->first_rx);
    release_end(wiring->first_tx);
}

static void attach(unix_socket_t* sock, vnode_t* rx, vnode_t* tx) {
    __atomic_store_n(&sock->tx, tx, __ATOMIC_RELEASE);
    __atomic_store_n(&sock->rx, rx, __ATOMIC_RELEASE);
    sock->state = UNIX_STATE_CONNECTED;
    unix_socket_apply_nonblock(sock);
}

int unix_socket_pair(unix_socket_t** first, unix_socket_t** second, uint32_t owner_pid) {
    wiring_t wiring;
    if (wiring_create(&wiring) != 0) return -UNIX_ENOMEM;

    unix_socket_t* a = unix_socket_create();
    unix_socket_t* b = unix_socket_create();
    if (!a || !b) {
        if (a) unix_socket_put(a);
        if (b) unix_socket_put(b);
        wiring_destroy_first(&wiring);
        release_end(wiring.second_rx);
        release_end(wiring.second_tx);
        return -UNIX_ENOMEM;
    }

    a->owner_pid = a->peer_pid = owner_pid;
    b->owner_pid = b->peer_pid = owner_pid;
    attach(a, wiring.first_rx, wiring.first_tx);
    attach(b, wiring.second_rx, wiring.second_tx);
    *first = a;
    *second = b;
    return 0;
}

int unix_socket_bind(unix_socket_t* sock, const unix_address_t* address) {
    unsigned long flags = unix_lock_irqsave();
    int result = 0;

    if (sock->state != UNIX_STATE_NEW) {
        result = -UNIX_EINVAL;
    } else {
        sock->local = *address;
        result = unix_registry_add(sock) ? 0 : -UNIX_EADDRINUSE;
        if (result == 0) sock->state = UNIX_STATE_BOUND;
    }

    unix_unlock_irqrestore(flags);
    return result;
}

int unix_socket_listen(unix_socket_t* sock, int backlog) {
    unsigned long flags = unix_lock_irqsave();
    int result = 0;

    if (sock->datagram || (sock->state != UNIX_STATE_BOUND && sock->state != UNIX_STATE_LISTENING)) {
        result = -UNIX_EOPNOTSUPP;
    } else {
        sock->backlog_max = backlog < 1 ? 1 : (backlog > UNIX_BACKLOG_MAX ? UNIX_BACKLOG_MAX : backlog);
        sock->state = UNIX_STATE_LISTENING;
    }

    unix_unlock_irqrestore(flags);
    return result;
}

static int check_can_connect(unix_socket_t* client, unix_socket_t* listener) {
    if (client->state == UNIX_STATE_CONNECTED) return -UNIX_EISCONN;
    if (client->state == UNIX_STATE_LISTENING) return -UNIX_EINVAL;
    if (!listener || listener->backlog_count >= listener->backlog_max) return -UNIX_ECONNREFUSED;
    return 0;
}

static void link_peers(unix_socket_t* client, unix_socket_t* server_half, unix_socket_t* listener) {
    server_half->local = listener->local;
    server_half->peer = client->local;
    server_half->owner_pid = listener->owner_pid;
    server_half->peer_pid = client->owner_pid;

    client->peer = listener->local;
    client->peer_pid = listener->owner_pid;
}

static int enqueue_connection(unix_socket_t* client, unix_socket_t* server_half, wiring_t* wiring, const unix_address_t* address) {
    unsigned long flags = unix_lock_irqsave();
    unix_socket_t* listener = unix_registry_find_listener(address);
    int result = check_can_connect(client, listener);

    if (result == 0) {
        link_peers(client, server_half, listener);
        listener->backlog[listener->backlog_count++] = server_half;
        attach(client, wiring->first_rx, wiring->first_tx);
        scheduler_wake_all(&listener->accept_wq);
    }

    unix_unlock_irqrestore(flags);
    return result;
}

int unix_socket_connect(unix_socket_t* sock, const unix_address_t* address) {
    wiring_t wiring;
    if (wiring_create(&wiring) != 0) return -UNIX_ENOMEM;

    unix_socket_t* server_half = unix_socket_create();
    if (!server_half) {
        wiring_destroy_first(&wiring);
        release_end(wiring.second_rx);
        release_end(wiring.second_tx);
        return -UNIX_ENOMEM;
    }
    attach(server_half, wiring.second_rx, wiring.second_tx);

    int result = enqueue_connection(sock, server_half, &wiring, address);
    if (result != 0) {
        unix_socket_put(server_half);
        wiring_destroy_first(&wiring);
    }
    return result;
}

static unix_socket_t* pop_connection(unix_socket_t* listener) {
    unix_socket_t* accepted = listener->backlog[0];
    listener->backlog_count--;
    for (int i = 0; i < listener->backlog_count; i++)
        listener->backlog[i] = listener->backlog[i + 1];
    return accepted;
}

int unix_socket_accept(unix_socket_t* listener, unix_socket_t** accepted) {
    for (;;) {
        uint64_t seq = wait_queue_snapshot(&listener->accept_wq);

        unsigned long flags = unix_lock_irqsave();
        bool listening = listener->state == UNIX_STATE_LISTENING;
        bool pending = listener->backlog_count > 0;
        if (listening && pending) *accepted = pop_connection(listener);
        unix_unlock_irqrestore(flags);

        if (!listening) return -UNIX_EINVAL;
        if (pending) return 0;
        if (listener->nonblock) return -UNIX_EAGAIN;

        if (!scheduler_wait_interruptible(&listener->accept_wq, seq))
            return -UNIX_ERESTART;
    }
}
