#include <config.h>

#include <exec/process.h>
#include <exec/scheduler.h>
#include <drivers/clock.h>
#include <fs/filesystem.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define IN_CLOEXEC      O_CLOEXEC
#define IN_NONBLOCK     O_NONBLOCK
#define IN_CREATE_FLAGS (IN_CLOEXEC | IN_NONBLOCK)

#define INOTIFY_MAX_WATCHES      128
#define INOTIFY_POLL_INTERVAL_NS 10000000ULL

typedef struct {
    vnode_t vnode;
    int refs;
    bool nonblock;
    vnode_t* watches[INOTIFY_MAX_WATCHES];
} inotify_t;

static const vnode_ops_t inotify_ops;

static inline inotify_t* inotify_of(vnode_t* node) {
    return (inotify_t*)node;
}

static void inotify_ref(vnode_t* node) {
    __atomic_add_fetch(&inotify_of(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void inotify_release(vnode_t* node) {
    inotify_t* in = inotify_of(node);
    if (__atomic_sub_fetch(&in->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(in);
}

static short inotify_poll(vnode_t* node, short events) {
    (void)node; (void)events;
    return 0;
}

// TODO: the VFS does not emit filesystem events yet
static int inotify_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)buffer; (void)size; (void)offset; (void)bytes_read;
    if (inotify_of(node)->nonblock) return -EAGAIN;

    while (scheduler_sleep_until(clock_get_ns_time() + INOTIFY_POLL_INTERVAL_NS));
    return SIGERR_RESTART;
}

static const vnode_ops_t inotify_ops = {
    .read = inotify_read,
    .ref = inotify_ref,
    .release = inotify_release,
    .poll = inotify_poll
};

static inotify_t* inotify_from_fd(process_t* process, int fd) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return NULL;

    vnode_t* node = process->fds[fd].vnode;
    if (!node || node->ops != &inotify_ops) return NULL;

    return inotify_of(node);
}

static int inotify_install(process_t* process, int flags) {
    if (flags & ~IN_CREATE_FLAGS) return -EINVAL;

    int slot = -1;
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) { slot = i; break; }
    }
    if (slot < 0) return -EMFILE;

    inotify_t* in = calloc(1, sizeof(*in));
    if (!in) return -ENOMEM;

    in->refs = 1;
    in->nonblock = flags & IN_NONBLOCK;
    in->vnode.ops = &inotify_ops;
    in->vnode.type = VNODE_TYPE_FILE;

    file_desc_t* desc = &process->fds[slot];
    desc->vnode = &in->vnode;
    desc->offset = 0;
    desc->flags = O_RDONLY | (flags & IN_CREATE_FLAGS);
    desc->path[0] = '\0';
    desc->used = true;

    return slot;
}

static int lookup_user_path(process_t* process, const char* upath, vnode_t** result) {
    char path[VFS_PATH_MAX];
    int len = strncpy_from_user(process, path, upath, VFS_PATH_MAX);
    if (len == -UACCESS_ENAMETOOLONG) return -ENAMETOOLONG;
    if (len < 0) return -EFAULT;

    char resolved[VFS_PATH_MAX];
    int res = process_resolve_at(process, VFS_AT_FDCWD, path, resolved);
    if (res != 0) return res;

    res = vfs_open(resolved, 0, result);
    if (res != 0) return res;

    if ((*result)->ops && (*result)->ops->release) (*result)->ops->release(*result);
    return 0;
}

static int inotify_watch(inotify_t* in, vnode_t* target) {
    int free_slot = -1;

    for (int i = 0; i < INOTIFY_MAX_WATCHES; i++) {
        if (in->watches[i] == target) return i + 1;
        if (!in->watches[i] && free_slot < 0) free_slot = i;
    }

    if (free_slot < 0) return -ENOMEM;

    in->watches[free_slot] = target;
    return free_slot + 1;
}

SYSCALL_DEFINE_LINUX(inotify_init) {
    (void)thread; (void)regs;
    if (!process) return SCRC(-EINVAL);
    return SCRC(inotify_install(process, 0));
}

SYSCALL_DEFINE_LINUX(inotify_init1) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(inotify_install(process, (int)regs->arg1));
}

SYSCALL_DEFINE_LINUX(inotify_add_watch) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    inotify_t* in = inotify_from_fd(process, (int)regs->arg1);
    if (!in) return SCRC(-EBADF);

    vnode_t* target = NULL;
    int res = lookup_user_path(process, (const char*)regs->arg2, &target);
    if (res != 0) return SCRC(res);

    return SCRC(inotify_watch(in, target));
}

SYSCALL_DEFINE_LINUX(inotify_rm_watch) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    inotify_t* in = inotify_from_fd(process, (int)regs->arg1);
    if (!in) return SCRC(-EBADF);

    int wd = (int)regs->arg2;
    if (wd < 1 || wd > INOTIFY_MAX_WATCHES || !in->watches[wd - 1]) return SCRC(-EINVAL);

    in->watches[wd - 1] = NULL;
    return SCRC(0);
}

#endif
