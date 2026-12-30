#pragma once

#include <config.h>
#include <exec/process.h>
#include <exec/unix/socket.h>

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define ENOPROTOOPT 92
#define EOPNOTSUPP  95
#define ENOTCONN    107

#define MSG_PEEK     0x02
#define MSG_CTRUNC   0x08
#define MSG_TRUNC    0x20
#define MSG_DONTWAIT 0x40

static inline unix_dgram_flags_t dgram_flags(int msg_flags) {
    return (unix_dgram_flags_t){
        .nonblock = msg_flags & MSG_DONTWAIT,
        .peek = msg_flags & MSG_PEEK,
    };
}

int read_unix_address(process_t* process, const void* uaddr, uint64_t len, unix_address_t* out);
unix_socket_t* socket_from_fd(process_t* process, int fd, int* error);
int write_unix_address(process_t* process, const unix_address_t* address, void* uaddr, void* ulen);

#endif
