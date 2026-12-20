#include <config.h>

#include <arch/common.h>
#include <exec/scheduler.h>
#include <fs/filesystem.h>
#include <lib/spinlock.h>
#include <lib/string.h>
#include <drivers/clock.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define EPOLL_CLOEXEC 0x80000

#define EPOLL_CTL_ADD 1
#define EPOLL_CTL_DEL 2
#define EPOLL_CTL_MOD 3

#define EPOLLONESHOT (1u << 30)

#define EPOLL_POLL_INTERVAL_NS 1000000ULL
#define NS_PER_MS              1000000ULL

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
#define EPOLL_PACKED __attribute__((packed))
#else
#define EPOLL_PACKED
#endif

struct epoll_event {
    uint32_t events;
    uint64_t data;
} EPOLL_PACKED;

typedef struct {
    bool used;
    bool disarmed;
    uint32_t events;
    uint64_t data;
    vnode_t* target;
} epoll_watch_t;

typedef struct {
    vnode_t vnode;
    int refs;
    spinlock_t lock;
    epoll_watch_t watches[MAX_FILES_PER_PROCESS];
} epoll_t;

static const vnode_ops_t epoll_ops;

static inline epoll_t* epoll_of(vnode_t* node) {
    return (epoll_t*)node;
}

static void epoll_ref(vnode_t* node) {
    __atomic_add_fetch(&epoll_of(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void epoll_release(vnode_t* node) {
    epoll_t* ep = epoll_of(node);
    if (__atomic_sub_fetch(&ep->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(ep);
}

static const vnode_ops_t epoll_ops = {
    .ref = epoll_ref,
    .release = epoll_release
};

static epoll_t* epoll_from_fd(process_t* process, int fd) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return NULL;

    vnode_t* node = process->fds[fd].vnode;
    if (!node || node->ops != &epoll_ops) return NULL;

    return epoll_of(node);
}

static short watch_revents(process_t* process, int fd, epoll_watch_t* watch) {
    vnode_t* node = process->fds[fd].vnode;
    short wanted = (short)(watch->events & (POLLIN | POLLOUT)) | POLLERR | POLLHUP;

    short revents;
    if (node->ops && node->ops->poll) revents = node->ops->poll(node, wanted);
    else revents = wanted & (POLLIN | POLLOUT);

    return revents & wanted;
}

static int epoll_collect(process_t* process, epoll_t* ep, struct epoll_event* out, int max) {
    int count = 0;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&ep->lock);

    for (int fd = 0; fd < MAX_FILES_PER_PROCESS && count < max; fd++) {
        epoll_watch_t* watch = &ep->watches[fd];
        if (!watch->used || watch->disarmed) continue;

        if (!process->fds[fd].used || process->fds[fd].vnode != watch->target) {
            watch->used = false;
            continue;
        }

        short revents = watch_revents(process, fd, watch);
        if (!revents) continue;

        out[count].events = (uint32_t)revents;
        out[count].data = watch->data;
        count++;

        if (watch->events & EPOLLONESHOT) watch->disarmed = true;
    }

    spinlock_release(&ep->lock);
    arch_restore_interrupts(irq);
    return count;
}

SYSCALL_DEFINE_LINUX(epoll_create1) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int flags = (int)regs->arg1;
    if (flags & ~EPOLL_CLOEXEC) return SCRC(-EINVAL);

    int slot = -1;
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) { slot = i; break; }
    }
    if (slot < 0) return SCRC(-EMFILE);

    epoll_t* ep = calloc(1, sizeof(*ep));
    if (!ep) return SCRC(-ENOMEM);

    spinlock_init(&ep->lock);
    ep->refs = 1;
    ep->vnode.ops = &epoll_ops;
    ep->vnode.type = VNODE_TYPE_FILE;

    file_desc_t* desc = &process->fds[slot];
    desc->vnode = &ep->vnode;
    desc->offset = 0;
    desc->flags = O_RDONLY | (flags & O_CLOEXEC);
    desc->path[0] = '\0';
    desc->used = true;

    return SCRC(slot);
}

SYSCALL_DEFINE_LINUX(epoll_ctl) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int op = (int)regs->arg2;
    int fd = (int)regs->arg3;

    epoll_t* ep = epoll_from_fd(process, (int)regs->arg1);
    if (!ep) return SCRC(-EBADF);

    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return SCRC(-EBADF);
    if (process->fds[fd].vnode == &ep->vnode) return SCRC(-EINVAL);

    struct epoll_event event = {0};
    if (op != EPOLL_CTL_DEL) {
        if (!regs->arg4 || copy_from_user(process, &event, (void*)regs->arg4, sizeof(event)) != 0)
            return SCRC(-EFAULT);
    }

    int err = 0;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&ep->lock);

    epoll_watch_t* watch = &ep->watches[fd];
    if (watch->used && watch->target != process->fds[fd].vnode) watch->used = false;

    switch (op) {
    case EPOLL_CTL_ADD:
        if (watch->used) { err = -EEXIST; break; }
        *watch = (epoll_watch_t){ .used = true, .events = event.events,
                                  .data = event.data, .target = process->fds[fd].vnode };
        break;
    case EPOLL_CTL_MOD:
        if (!watch->used) { err = -ENOENT; break; }
        watch->events = event.events;
        watch->data = event.data;
        watch->disarmed = false;
        break;
    case EPOLL_CTL_DEL:
        if (!watch->used) { err = -ENOENT; break; }
        watch->used = false;
        break;
    default:
        err = -EINVAL;
    }

    spinlock_release(&ep->lock);
    arch_restore_interrupts(irq);
    return SCRC(err);
}

SYSCALL_DEFINE_LINUX(epoll_pwait) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    void* uevents = (void*)regs->arg2;
    int maxevents = (int)regs->arg3;
    int timeout_ms = (int)regs->arg4;

    epoll_t* ep = epoll_from_fd(process, (int)regs->arg1);
    if (!ep) return SCRC(-EBADF);
    if (maxevents <= 0) return SCRC(-EINVAL);
    if (!uevents) return SCRC(-EFAULT);
    if (maxevents > MAX_FILES_PER_PROCESS) maxevents = MAX_FILES_PER_PROCESS;

    struct epoll_event ready[MAX_FILES_PER_PROCESS];
    uint64_t deadline = clock_get_ns_time() + (uint64_t)(timeout_ms > 0 ? timeout_ms : 0) * NS_PER_MS;

    int count;
    for (;;) {
        count = epoll_collect(process, ep, ready, maxevents);
        if (count > 0 || timeout_ms == 0) break;

        uint64_t now = clock_get_ns_time();
        if (timeout_ms > 0 && now >= deadline) break;

        uint64_t wake = now + EPOLL_POLL_INTERVAL_NS;
        if (timeout_ms > 0 && wake > deadline) wake = deadline;
        if (!scheduler_sleep_until(wake)) {
            count = -EINTR;
            break;
        }
    }

    if (count > 0 && copy_to_user(process, uevents, ready, (size_t)count * sizeof(ready[0])) != 0)
        return SCRC(-EFAULT);

    return SCRC(count);
}

#endif
