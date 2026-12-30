#pragma once

#include <exec/scheduler.h>
#include <lib/spinlock.h>
#include <exec/unix/socket.h>

#define UNIX_BACKLOG_MAX 8
#define UNIX_MAX_BOUND   128

#define UNIX_DGRAM_QUEUE_MESSAGES 128
#define UNIX_DGRAM_QUEUE_BYTES    (256 * 1024)

#define UNIX_POLLIN  0x001
#define UNIX_POLLOUT 0x004
#define UNIX_POLLERR 0x008
#define UNIX_POLLHUP 0x010

typedef enum {
    UNIX_STATE_NEW,
    UNIX_STATE_BOUND,
    UNIX_STATE_LISTENING,
    UNIX_STATE_CONNECTED
} unix_state_t;

typedef struct unix_dgram {
    struct unix_dgram* next;
    uint32_t sender_pid;
    unix_address_t sender;
    uint64_t length;
    uint8_t data[];
} unix_dgram_t;

struct unix_socket {
    vnode_t vnode;
    int refs;
    bool nonblock;
    unix_state_t state;
    unix_address_t local;
    unix_address_t peer;
    uint32_t owner_pid;
    uint32_t peer_pid;
    vnode_t* rx;
    vnode_t* tx;
    unix_socket_t* backlog[UNIX_BACKLOG_MAX];
    int backlog_count;
    int backlog_max;
    wait_queue_t accept_wq;

    bool datagram;
    bool passcred;
    uint64_t id;
    uint64_t partner_id;
    unix_socket_t* next_datagram;
    unix_dgram_t* queue_head;
    unix_dgram_t* queue_tail;
    uint32_t queued_messages;
    uint64_t queued_bytes;
    wait_queue_t receive_wq;
};

extern spinlock_t unix_lock;
extern const vnode_ops_t unix_socket_ops;

unsigned long unix_lock_irqsave(void);
void unix_unlock_irqrestore(unsigned long flags);

void unix_socket_apply_nonblock(unix_socket_t* sock);

void unix_registry_remove(unix_socket_t* sock);
bool unix_registry_add(unix_socket_t* sock);
unix_socket_t* unix_registry_find_listener(const unix_address_t* address);
unix_socket_t* unix_registry_find_datagram(const unix_address_t* address);

void unix_dgram_destroy(unix_socket_t* sock);
short unix_dgram_poll(unix_socket_t* sock, short events);
