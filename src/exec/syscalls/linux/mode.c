#include <config.h>

#include <fs/console.h>
#include <fs/vnode.h>

#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define S_IFSOCK 0140000
#define S_IFREG  0100000
#define S_IFDIR  0040000
#define S_IFCHR  0020000
#define S_IFIFO  0010000

#define PERMISSION_BITS 07777

static uint32_t type_bits(const vnode_t* vnode) {
    switch (vnode->type) {
    case VNODE_TYPE_DIR:    return S_IFDIR;
    case VNODE_TYPE_CHR:    return S_IFCHR;
    case VNODE_TYPE_SOCKET: return S_IFSOCK;
    case VNODE_TYPE_FIFO:   return S_IFIFO;
    default:                return vnode_is_console(vnode) ? S_IFCHR : S_IFREG;
    }
}

static uint32_t default_permissions(const vnode_t* vnode) {
    switch (vnode->type) {
    case VNODE_TYPE_DIR:    return 0755;
    case VNODE_TYPE_CHR:    return 0666;
    case VNODE_TYPE_SOCKET: return 0600;
    case VNODE_TYPE_FIFO:   return 0600;
    default:                return vnode_is_console(vnode) ? 0666 : 0644;
    }
}

uint32_t linux_vnode_stat_mode(const vnode_t* vnode) {
    uint32_t permissions = vnode->mode_set
        ? (vnode->mode & PERMISSION_BITS)
        : default_permissions(vnode);
    return type_bits(vnode) | permissions;
}

bool linux_vnode_has_no_size(const vnode_t* vnode) {
    return (vnode->type != VNODE_TYPE_DIR && vnode->type != VNODE_TYPE_FILE)
        || vnode_is_console(vnode);
}

#endif
