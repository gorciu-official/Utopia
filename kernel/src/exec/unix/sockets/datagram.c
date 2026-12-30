#include <exec/process.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "internal.h"

static unix_socket_t* datagram_sockets;
static uint64_t next_datagram_id = 1;
static wait_queue_t space_wq;

unix_socket_t* unix_dgram_create(void) {
    unix_socket_t* sock = unix_socket_create();
    if (!sock) return NULL;

    unsigned long flags = unix_lock_irqsave();
    sock->datagram = true;
    sock->id = next_datagram_id++;
    sock->next_datagram = datagram_sockets;
    datagram_sockets = sock;
    unix_unlock_irqrestore(flags);
    return sock;
}

int unix_dgram_pair(unix_socket_t** first, unix_socket_t** second, uint32_t owner_pid) {
    unix_socket_t* a = unix_dgram_create();
    unix_socket_t* b = unix_dgram_create();
    if (!a || !b) {
        if (a) unix_socket_put(a);
        if (b) unix_socket_put(b);
        return -UNIX_ENOMEM;
    }

    a->owner_pid = a->peer_pid = owner_pid;
    b->owner_pid = b->peer_pid = owner_pid;
    a->partner_id = b->id;
    b->partner_id = a->id;
    a->state = b->state = UNIX_STATE_CONNECTED;
    *first = a;
    *second = b;
    return 0;
}

static unix_socket_t* find_by_id(uint64_t id) {
    for (unix_socket_t* sock = datagram_sockets; sock; sock = sock->next_datagram)
        if (sock->id == id) return sock;

    return NULL;
}

int unix_dgram_connect(unix_socket_t* sock, const unix_address_t* address) {
    unsigned long flags = unix_lock_irqsave();
    unix_socket_t* target = unix_registry_find_datagram(address);
    if (target) {
        sock->partner_id = target->id;
        sock->peer = target->local;
        sock->peer_pid = target->owner_pid;
        sock->state = UNIX_STATE_CONNECTED;
    }
    unix_unlock_irqrestore(flags);

    return target ? 0 : -UNIX_ECONNREFUSED;
}

static bool queue_has_room(const unix_socket_t* sock, uint64_t length) {
    return sock->queued_messages < UNIX_DGRAM_QUEUE_MESSAGES
        && sock->queued_bytes + length <= UNIX_DGRAM_QUEUE_BYTES;
}

static void queue_push(unix_socket_t* sock, unix_dgram_t* message) {
    if (sock->queue_tail) sock->queue_tail->next = message;
    else sock->queue_head = message;

    sock->queue_tail = message;
    sock->queued_messages++;
    sock->queued_bytes += message->length;
    scheduler_wake_all(&sock->receive_wq);
}

static unix_dgram_t* queue_pop(unix_socket_t* sock) {
    unix_dgram_t* message = sock->queue_head;
    if (!message) return NULL;

    sock->queue_head = message->next;
    if (!sock->queue_head) sock->queue_tail = NULL;
    sock->queued_messages--;
    sock->queued_bytes -= message->length;
    return message;
}

static int try_deliver(unix_socket_t* sock, const unix_address_t* destination, unix_dgram_t* message) {
    unsigned long flags = unix_lock_irqsave();
    unix_socket_t* target = destination ? unix_registry_find_datagram(destination)
                                        : find_by_id(sock->partner_id);
    int result = 0;

    if (!target) {
        result = destination || sock->partner_id ? -UNIX_ECONNREFUSED : -UNIX_EDESTADDRREQ;
    } else if (!queue_has_room(target, message->length)) {
        result = -UNIX_EAGAIN;
    } else {
        message->sender = sock->local;
        queue_push(target, message);
    }

    unix_unlock_irqrestore(flags);
    return result;
}

static unix_dgram_t* message_create(const void* data, uint64_t length) {
    unix_dgram_t* message = calloc(1, sizeof(*message) + length);
    if (!message) return NULL;

    process_t* process = process_get_current();
    message->sender_pid = process ? process->pid : 0;
    message->length = length;
    memcpy(message->data, data, length);
    return message;
}

int unix_dgram_send(unix_socket_t* sock, const unix_address_t* destination,
                    const void* data, uint64_t length, unix_dgram_flags_t flags) {
    if (length > UNIX_DGRAM_MAX) return -UNIX_EMSGSIZE;

    unix_dgram_t* message = message_create(data, length);
    if (!message) return -UNIX_ENOMEM;

    for (;;) {
        uint64_t seq = wait_queue_snapshot(&space_wq);
        int result = try_deliver(sock, destination, message);
        if (result == 0) return (int)length;

        if (result == -UNIX_EAGAIN && !flags.nonblock && !sock->nonblock) {
            if (scheduler_wait_interruptible(&space_wq, seq)) continue;
            result = -UNIX_ERESTART;
        }

        free(message);
        return result;
    }
}

static uint64_t copy_message(const unix_dgram_t* message, void* buffer, uint64_t capacity,
                             unix_dgram_info_t* info) {
    uint64_t copied = message->length < capacity ? message->length : capacity;
    memcpy(buffer, message->data, copied);

    info->sender_pid = message->sender_pid;
    info->sender = message->sender;
    info->length = message->length;
    return copied;
}

static int try_receive(unix_socket_t* sock, void* buffer, uint64_t capacity,
                       unix_dgram_info_t* info, bool peek) {
    unsigned long flags = unix_lock_irqsave();
    unix_dgram_t* message = peek ? sock->queue_head : queue_pop(sock);
    int result = message ? (int)copy_message(message, buffer, capacity, info) : -UNIX_EAGAIN;
    unix_unlock_irqrestore(flags);

    if (message && !peek) {
        free(message);
        scheduler_wake_all(&space_wq);
    }
    return result;
}

int unix_dgram_receive(unix_socket_t* sock, void* buffer, uint64_t capacity,
                       unix_dgram_info_t* info, unix_dgram_flags_t flags) {
    for (;;) {
        uint64_t seq = wait_queue_snapshot(&sock->receive_wq);
        int result = try_receive(sock, buffer, capacity, info, flags.peek);

        if (result != -UNIX_EAGAIN || flags.nonblock || sock->nonblock) return result;
        if (!scheduler_wait_interruptible(&sock->receive_wq, seq)) return -UNIX_ERESTART;
    }
}

short unix_dgram_poll(unix_socket_t* sock, short events) {
    unsigned long flags = unix_lock_irqsave();
    unix_socket_t* partner = find_by_id(sock->partner_id);
    short ready = 0;

    if (sock->queue_head) ready |= events & UNIX_POLLIN;
    if (!partner || queue_has_room(partner, 0)) ready |= events & UNIX_POLLOUT;

    unix_unlock_irqrestore(flags);
    return ready;
}

static void unlink_datagram(unix_socket_t* sock) {
    unix_socket_t** link = &datagram_sockets;
    while (*link && *link != sock)
        link = &(*link)->next_datagram;

    if (*link) *link = sock->next_datagram;
}

void unix_dgram_destroy(unix_socket_t* sock) {
    unsigned long flags = unix_lock_irqsave();
    unlink_datagram(sock);
    unix_unlock_irqrestore(flags);

    unix_dgram_t* message;
    while ((message = queue_pop(sock)))
        free(message);

    scheduler_wake_all(&space_wq);
}
