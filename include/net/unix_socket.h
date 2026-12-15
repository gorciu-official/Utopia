#pragma once

#include <types.h>
#include <fs/vnode.h>

#define UNIX_PATH_MAX 108

#define UNIX_ENOMEM        12
#define UNIX_EINVAL        22
#define UNIX_EOPNOTSUPP    95
#define UNIX_EADDRINUSE    98
#define UNIX_EISCONN       106
#define UNIX_ENOTCONN      107
#define UNIX_ECONNREFUSED  111
#define UNIX_ERESTART      512

typedef struct unix_socket unix_socket_t;

unix_socket_t* unix_socket_create(void);
void unix_socket_put(unix_socket_t* sock);

int unix_socket_pair(unix_socket_t** first, unix_socket_t** second);
int unix_socket_bind(unix_socket_t* sock, const char* path);
int unix_socket_listen(unix_socket_t* sock, int backlog);
int unix_socket_connect(unix_socket_t* sock, const char* path);
int unix_socket_accept(unix_socket_t* listener, unix_socket_t** accepted);

bool vnode_is_unix_socket(const vnode_t* node);
vnode_t* unix_socket_vnode(unix_socket_t* sock);
unix_socket_t* unix_socket_from_vnode(vnode_t* node);
