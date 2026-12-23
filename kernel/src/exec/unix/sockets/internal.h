#pragma once

#include <exec/scheduler.h>
#include <lib/spinlock.h>
#include <exec/unix/socket.h>

#define UNIX_BACKLOG_MAX 8
#define UNIX_MAX_BOUND   32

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
};

extern spinlock_t unix_lock;
extern const vnode_ops_t unix_socket_ops;

unsigned long unix_lock_irqsave(void);
void unix_unlock_irqrestore(unsigned long flags);

void unix_socket_apply_nonblock(unix_socket_t* sock);

void unix_registry_remove(unix_socket_t* sock);
bool unix_registry_add(unix_socket_t* sock);
unix_socket_t* unix_registry_find_listener(const unix_address_t* address);
