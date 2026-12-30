#include <config.h>

#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <fs/filesystem.h>
#include <lib/string.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define SFD_CLOEXEC      O_CLOEXEC
#define SFD_NONBLOCK     O_NONBLOCK
#define SFD_CREATE_FLAGS (SFD_CLOEXEC | SFD_NONBLOCK)

struct linux_signalfd_siginfo {
    uint32_t ssi_signo;
    int32_t ssi_errno;
    int32_t ssi_code;
    uint32_t ssi_pid;
    uint8_t unused_before_addr[56];
    uint64_t ssi_addr;
    uint8_t unused_after_addr[48];
};

_Static_assert(sizeof(struct linux_signalfd_siginfo) == 128, "signalfd_siginfo layout");

typedef struct {
    vnode_t vnode;
    int refs;
    bool nonblock;
    sigmask_t mask;
} signalfd_t;

static const vnode_ops_t signalfd_ops;

static inline signalfd_t* signalfd_of(vnode_t* node) {
    return (signalfd_t*)node;
}

static void signalfd_ref(vnode_t* node) {
    __atomic_add_fetch(&signalfd_of(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void signalfd_release(vnode_t* node) {
    signalfd_t* sfd = signalfd_of(node);
    if (__atomic_sub_fetch(&sfd->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(sfd);
}

static bool signalfd_has_pending(const signalfd_t* sfd, process_t* process) {
    return (__atomic_load_n(&process->signals.pending, __ATOMIC_SEQ_CST) & sfd->mask) != 0;
}

static short signalfd_poll(vnode_t* node, short events) {
    process_t* process = process_get_current();
    if (!process || !signalfd_has_pending(signalfd_of(node), process)) return 0;

    return events & POLLIN;
}

static uint64_t signalfd_drain(const signalfd_t* sfd, process_t* process,
                               struct linux_signalfd_siginfo* out, uint64_t capacity) {
    uint64_t count = 0;
    sig_info_t info;
    int sig;

    while (count < capacity && (sig = unix_signal_take(process, sfd->mask, &info))) {
        out[count++] = (struct linux_signalfd_siginfo){
            .ssi_signo = (uint32_t)sig,
            .ssi_code = info.code,
            .ssi_pid = info.sender_pid,
            .ssi_addr = info.addr,
        };
    }

    return count;
}

static int signalfd_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)offset;
    signalfd_t* sfd = signalfd_of(node);
    process_t* process = process_get_current();
    uint64_t capacity = size / sizeof(struct linux_signalfd_siginfo);
    if (!process || !capacity) return -EINVAL;

    for (;;) {
        uint64_t seq = wait_queue_snapshot(&process->signal_wq);
        uint64_t count = signalfd_drain(sfd, process, buffer, capacity);

        if (count) {
            *bytes_read = count * sizeof(struct linux_signalfd_siginfo);
            return 0;
        }

        if (sfd->nonblock) return -EAGAIN;
        if (!scheduler_wait_interruptible(&process->signal_wq, seq)) return SIGERR_RESTART;
    }
}

static const vnode_ops_t signalfd_ops = {
    .read = signalfd_read,
    .ref = signalfd_ref,
    .release = signalfd_release,
    .poll = signalfd_poll
};

static int signalfd_install(process_t* process, sigmask_t mask, int flags) {
    int slot = -1;
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) { slot = i; break; }
    }
    if (slot < 0) return -EMFILE;

    signalfd_t* sfd = calloc(1, sizeof(*sfd));
    if (!sfd) return -ENOMEM;

    sfd->refs = 1;
    sfd->nonblock = flags & SFD_NONBLOCK;
    sfd->mask = mask;
    sfd->vnode.ops = &signalfd_ops;
    sfd->vnode.type = VNODE_TYPE_FILE;

    file_desc_t* desc = &process->fds[slot];
    desc->vnode = &sfd->vnode;
    desc->offset = 0;
    desc->flags = O_RDONLY | (flags & SFD_CREATE_FLAGS);
    desc->path[0] = '\0';
    desc->used = true;

    return slot;
}

static int signalfd_update(process_t* process, int fd, sigmask_t mask) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return -EBADF;

    vnode_t* node = process->fds[fd].vnode;
    if (!node || node->ops != &signalfd_ops) return -EINVAL;

    signalfd_of(node)->mask = mask;
    return fd;
}

static int signalfd_common(process_t* process, const syscall_regs_t* regs, int flags) {
    sigmask_t mask;
    if (regs->arg3 != sizeof(mask) || (flags & ~SFD_CREATE_FLAGS)) return -EINVAL;
    if (copy_from_user(process, &mask, (const void*)regs->arg2, sizeof(mask)) != 0) return -EFAULT;
    mask &= ~SIG_UNBLOCKABLE;

    int fd = (int)regs->arg1;
    return fd == -1 ? signalfd_install(process, mask, flags) : signalfd_update(process, fd, mask);
}

SYSCALL_DEFINE_LINUX(signalfd) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(signalfd_common(process, regs, 0));
}

SYSCALL_DEFINE_LINUX(signalfd4) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);
    return SCRC(signalfd_common(process, regs, (int)regs->arg4));
}

#endif
