#pragma once

#include <types.h>
#include <fs/vnode.h>

#define UNIX_PATH_MAX 108

#define UNIX_EAGAIN        11
#define UNIX_ENOMEM        12
#define UNIX_EINVAL        22
#define UNIX_EDESTADDRREQ  89
#define UNIX_EMSGSIZE      90
#define UNIX_EOPNOTSUPP    95
#define UNIX_EADDRINUSE    98
#define UNIX_EISCONN       106
#define UNIX_ENOTCONN      107
#define UNIX_ECONNREFUSED  111
#define UNIX_ERESTART      512

typedef struct unix_socket unix_socket_t;

typedef struct {
    uint32_t length;
    bool abstract;
    char name[UNIX_PATH_MAX];
} unix_address_t;

unix_socket_t* unix_socket_create(void);
void unix_socket_put(unix_socket_t* sock);

void unix_socket_set_owner(unix_socket_t* sock, uint32_t pid);
void unix_socket_local_address(unix_socket_t* sock, unix_address_t* out);
void unix_socket_peer_address(unix_socket_t* sock, unix_address_t* out);
uint32_t unix_socket_peer_pid(unix_socket_t* sock);
bool unix_socket_is_listening(unix_socket_t* sock);
bool unix_socket_is_connected(unix_socket_t* sock);

int unix_socket_pair(unix_socket_t** first, unix_socket_t** second, uint32_t owner_pid);
int unix_socket_bind(unix_socket_t* sock, const unix_address_t* address);
int unix_socket_listen(unix_socket_t* sock, int backlog);
int unix_socket_connect(unix_socket_t* sock, const unix_address_t* address);
int unix_socket_accept(unix_socket_t* listener, unix_socket_t** accepted);

void unix_socket_set_nonblock(unix_socket_t* sock, bool nonblock);

bool vnode_is_unix_socket(const vnode_t* node);
vnode_t* unix_socket_vnode(unix_socket_t* sock);
unix_socket_t* unix_socket_from_vnode(vnode_t* node);

#define UNIX_DGRAM_MAX (64 * 1024)

typedef struct {
    uint32_t sender_pid;
    unix_address_t sender;
    uint64_t length;
} unix_dgram_info_t;

typedef struct {
    bool nonblock;
    bool peek;
} unix_dgram_flags_t;

unix_socket_t* unix_dgram_create(void);
int unix_dgram_pair(unix_socket_t** first, unix_socket_t** second, uint32_t owner_pid);
int unix_dgram_connect(unix_socket_t* sock, const unix_address_t* address);
int unix_dgram_send(unix_socket_t* sock, const unix_address_t* destination,
                    const void* data, uint64_t length, unix_dgram_flags_t flags);
int unix_dgram_receive(unix_socket_t* sock, void* buffer, uint64_t capacity,
                       unix_dgram_info_t* info, unix_dgram_flags_t flags);

bool unix_socket_is_datagram(const unix_socket_t* sock);
void unix_socket_set_passcred(unix_socket_t* sock, bool enabled);
bool unix_socket_passcred(const unix_socket_t* sock);
