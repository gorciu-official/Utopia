#include <arch/common.h>
#include <lib/string.h>
#include <mm/pmm.h>

#include "internal.h"

spinlock_t unix_lock;

static unix_socket_t* bound_sockets[UNIX_MAX_BOUND];

unsigned long unix_lock_irqsave(void) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&unix_lock);
    return flags;
}

void unix_unlock_irqrestore(unsigned long flags) {
    spinlock_release(&unix_lock);
    arch_restore_interrupts(flags);
}

static bool address_equal(const unix_address_t* a, const unix_address_t* b) {
    return a->abstract == b->abstract
        && a->length == b->length
        && memcmp(a->name, b->name, a->length) == 0;
}

static bool address_in_use(const unix_address_t* address) {
    for (int i = 0; i < UNIX_MAX_BOUND; i++) {
        if (bound_sockets[i] && address_equal(&bound_sockets[i]->local, address))
            return true;
    }
    return false;
}

bool unix_registry_add(unix_socket_t* sock) {
    if (address_in_use(&sock->local)) return false;

    for (int i = 0; i < UNIX_MAX_BOUND; i++) {
        // fuck i have no idea on how to format this lol. without spaces it looks ugly
        // and with spaces it looks ugly too.

        if (bound_sockets[i])
            continue;

        bound_sockets[i] = sock;
        return true;
    }
    return false;
}

void unix_registry_remove(unix_socket_t* sock) {
    for (int i = 0; i < UNIX_MAX_BOUND; i++) {
        if (bound_sockets[i] == sock) bound_sockets[i] = NULL;
    }
}

unix_socket_t* unix_registry_find_listener(const unix_address_t* address) {
    for (int i = 0; i < UNIX_MAX_BOUND; i++) {
        unix_socket_t* sock = bound_sockets[i];
        if (sock && sock->state == UNIX_STATE_LISTENING && address_equal(&sock->local, address))
            return sock;
    }
    return NULL;
}

unix_socket_t* unix_registry_find_datagram(const unix_address_t* address) {
    for (int i = 0; i < UNIX_MAX_BOUND; i++) {
        unix_socket_t* sock = bound_sockets[i];
        if (sock && sock->datagram && address_equal(&sock->local, address))
            return sock;
    }
    return NULL;
}
