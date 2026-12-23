#include <fs/vnode.h>
#include <mm/pmm.h>
#include <exec/unix/inet.h>

// TODO: replace with real networking, for now programs can only create the socket
typedef struct {
    vnode_t vnode;
    int refs;
} inet_stub_socket_t;

static void inet_stub_ref(vnode_t* node) {
    __atomic_add_fetch(&((inet_stub_socket_t*)node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void inet_stub_release(vnode_t* node) {
    inet_stub_socket_t* sock = (inet_stub_socket_t*)node;
    if (__atomic_sub_fetch(&sock->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(sock);
}

static int inet_stub_ioctl(vnode_t* node, struct process* proc, unsigned long cmd, void* arg) {
    (void)node; (void)proc; (void)cmd; (void)arg;
    return -VFS_ENODEV;
}

static const vnode_ops_t inet_stub_ops = {
    .ref     = inet_stub_ref,
    .release = inet_stub_release,
    .ioctl   = inet_stub_ioctl,
};

vnode_t* inet_stub_socket_create(void) {
    inet_stub_socket_t* sock = calloc(1, sizeof(*sock));
    if (!sock) return NULL;

    sock->refs = 1;
    sock->vnode.ops = &inet_stub_ops;
    sock->vnode.type = VNODE_TYPE_SOCKET;
    return &sock->vnode;
}
