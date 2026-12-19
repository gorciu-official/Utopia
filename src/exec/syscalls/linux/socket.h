#pragma once

#include <config.h>
#include <exec/process.h>
#include <exec/unix/socket.h>

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define ENOPROTOOPT 92
#define EOPNOTSUPP  95
#define ENOTCONN    107

unix_socket_t* socket_from_fd(process_t* process, int fd, int* error);
int write_unix_address(process_t* process, const unix_address_t* address, void* uaddr, void* ulen);

#endif
