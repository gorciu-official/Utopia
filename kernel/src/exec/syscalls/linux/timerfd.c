#include <config.h>

#include <arch/common.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <fs/filesystem.h>
#include <lib/spinlock.h>
#include <lib/string.h>
#include <drivers/clock.h>
#include <mm/pmm.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define TFD_CLOEXEC        O_CLOEXEC
#define TFD_NONBLOCK       O_NONBLOCK
#define TFD_TIMER_ABSTIME  1
#define TFD_TIMER_CANCEL_ON_SET 2
#define TFD_CREATE_FLAGS   (TFD_CLOEXEC | TFD_NONBLOCK)
#define TFD_SETTIME_FLAGS  (TFD_TIMER_ABSTIME | TFD_TIMER_CANCEL_ON_SET)

#define TIMERFD_POLL_INTERVAL_NS 1000000ULL

struct linux_itimerspec {
    struct linux_timespec it_interval;
    struct linux_timespec it_value;
};

typedef struct {
    vnode_t vnode;
    int refs;
    spinlock_t lock;
    bool nonblock;
    bool armed;
    uint64_t deadline_ns;
    uint64_t interval_ns;
    uint64_t expirations;
} timerfd_t;

static const vnode_ops_t timerfd_ops;

static inline timerfd_t* timerfd_of(vnode_t* node) {
    return (timerfd_t*)node;
}

static bool timespec_valid(const struct linux_timespec* ts) {
    return ts->tv_sec >= 0 && ts->tv_nsec >= 0 && ts->tv_nsec < (int64_t)LINUX_NS_PER_SEC;
}

static uint64_t timespec_to_ns(const struct linux_timespec* ts) {
    return (uint64_t)ts->tv_sec * LINUX_NS_PER_SEC + (uint64_t)ts->tv_nsec;
}

static struct linux_timespec ns_to_timespec(uint64_t ns) {
    return (struct linux_timespec){
        .tv_sec = (int64_t)(ns / LINUX_NS_PER_SEC),
        .tv_nsec = (int64_t)(ns % LINUX_NS_PER_SEC)
    };
}

static void timerfd_collect_expirations(timerfd_t* tfd, uint64_t now) {
    if (!tfd->armed || now < tfd->deadline_ns) return;

    if (!tfd->interval_ns) {
        tfd->expirations++;
        tfd->armed = false;
        return;
    }

    uint64_t ticks = 1 + (now - tfd->deadline_ns) / tfd->interval_ns;
    tfd->expirations += ticks;
    tfd->deadline_ns += ticks * tfd->interval_ns;
}

static unsigned long timerfd_lock(timerfd_t* tfd) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&tfd->lock);
    return irq;
}

static void timerfd_unlock(timerfd_t* tfd, unsigned long irq) {
    spinlock_release(&tfd->lock);
    arch_restore_interrupts(irq);
}

static void timerfd_ref(vnode_t* node) {
    __atomic_add_fetch(&timerfd_of(node)->refs, 1, __ATOMIC_ACQ_REL);
}

static void timerfd_release(vnode_t* node) {
    timerfd_t* tfd = timerfd_of(node);
    if (__atomic_sub_fetch(&tfd->refs, 1, __ATOMIC_ACQ_REL) == 0)
        free(tfd);
}

static short timerfd_poll(vnode_t* node, short events) {
    timerfd_t* tfd = timerfd_of(node);

    unsigned long irq = timerfd_lock(tfd);
    timerfd_collect_expirations(tfd, clock_get_ns_time());
    bool readable = tfd->expirations > 0;
    timerfd_unlock(tfd, irq);

    return readable ? (events & POLLIN) : 0;
}

static uint64_t timerfd_next_wake(timerfd_t* tfd, uint64_t now) {
    uint64_t poll_wake = now + TIMERFD_POLL_INTERVAL_NS;
    if (!tfd->armed || tfd->deadline_ns > poll_wake) return poll_wake;
    return tfd->deadline_ns;
}

static int timerfd_read(vnode_t* node, void* buffer, uint64_t size, uint64_t offset, uint64_t* bytes_read) {
    (void)offset;
    timerfd_t* tfd = timerfd_of(node);
    if (size < sizeof(uint64_t)) return -EINVAL;

    for (;;) {
        unsigned long irq = timerfd_lock(tfd);
        uint64_t now = clock_get_ns_time();
        timerfd_collect_expirations(tfd, now);

        if (tfd->expirations) {
            *(uint64_t*)buffer = tfd->expirations;
            tfd->expirations = 0;
            timerfd_unlock(tfd, irq);
            *bytes_read = sizeof(uint64_t);
            return 0;
        }

        uint64_t wake = timerfd_next_wake(tfd, now);
        bool nonblock = tfd->nonblock;
        timerfd_unlock(tfd, irq);

        if (nonblock) return -EAGAIN;
        if (!scheduler_sleep_until(wake)) return SIGERR_RESTART;
    }
}

static const vnode_ops_t timerfd_ops = {
    .read = timerfd_read,
    .ref = timerfd_ref,
    .release = timerfd_release,
    .poll = timerfd_poll
};

static bool timerfd_clock_supported(int clockid) {
    switch (clockid) {
    case LINUX_CLOCK_REALTIME:
    case LINUX_CLOCK_MONOTONIC:
    case LINUX_CLOCK_BOOTTIME:
        return true;
    default:
        return false;
    }
}

static timerfd_t* timerfd_from_fd(process_t* process, int fd) {
    if (fd < 0 || fd >= MAX_FILES_PER_PROCESS || !process->fds[fd].used) return NULL;

    vnode_t* node = process->fds[fd].vnode;
    if (!node || node->ops != &timerfd_ops) return NULL;

    return timerfd_of(node);
}

static struct linux_itimerspec timerfd_snapshot(timerfd_t* tfd, uint64_t now) {
    struct linux_itimerspec spec = {0};
    spec.it_interval = ns_to_timespec(tfd->interval_ns);
    if (tfd->armed && tfd->deadline_ns > now)
        spec.it_value = ns_to_timespec(tfd->deadline_ns - now);
    return spec;
}

SYSCALL_DEFINE_LINUX(timerfd_create) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int clockid = (int)regs->arg1;
    int flags = (int)regs->arg2;
    if (!timerfd_clock_supported(clockid) || (flags & ~TFD_CREATE_FLAGS)) return SCRC(-EINVAL);

    int slot = -1;
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (!process->fds[i].used) { slot = i; break; }
    }
    if (slot < 0) return SCRC(-EMFILE);

    timerfd_t* tfd = calloc(1, sizeof(*tfd));
    if (!tfd) return SCRC(-ENOMEM);

    spinlock_init(&tfd->lock);
    tfd->refs = 1;
    tfd->nonblock = flags & TFD_NONBLOCK;
    tfd->vnode.ops = &timerfd_ops;
    tfd->vnode.type = VNODE_TYPE_FILE;

    file_desc_t* desc = &process->fds[slot];
    desc->vnode = &tfd->vnode;
    desc->offset = 0;
    desc->flags = O_RDONLY | (flags & (O_CLOEXEC | O_NONBLOCK));
    desc->path[0] = '\0';
    desc->used = true;

    return SCRC(slot);
}

SYSCALL_DEFINE_LINUX(timerfd_settime) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int flags = (int)regs->arg2;
    if (flags & ~TFD_SETTIME_FLAGS) return SCRC(-EINVAL);

    timerfd_t* tfd = timerfd_from_fd(process, (int)regs->arg1);
    if (!tfd) return SCRC(-EBADF);

    struct linux_itimerspec next;
    if (!regs->arg3 || copy_from_user(process, &next, (void*)regs->arg3, sizeof(next)) != 0)
        return SCRC(-EFAULT);
    if (!timespec_valid(&next.it_value) || !timespec_valid(&next.it_interval))
        return SCRC(-EINVAL);

    unsigned long irq = timerfd_lock(tfd);
    uint64_t now = clock_get_ns_time();
    timerfd_collect_expirations(tfd, now);
    struct linux_itimerspec previous = timerfd_snapshot(tfd, now);

    uint64_t value_ns = timespec_to_ns(&next.it_value);
    tfd->armed = value_ns != 0;
    tfd->interval_ns = timespec_to_ns(&next.it_interval);
    tfd->deadline_ns = (flags & TFD_TIMER_ABSTIME) ? value_ns : now + value_ns;
    tfd->expirations = 0;
    timerfd_unlock(tfd, irq);

    if (regs->arg4 && copy_to_user(process, (void*)regs->arg4, &previous, sizeof(previous)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(timerfd_gettime) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    timerfd_t* tfd = timerfd_from_fd(process, (int)regs->arg1);
    if (!tfd) return SCRC(-EBADF);
    if (!regs->arg2) return SCRC(-EFAULT);

    unsigned long irq = timerfd_lock(tfd);
    uint64_t now = clock_get_ns_time();
    timerfd_collect_expirations(tfd, now);
    struct linux_itimerspec current = timerfd_snapshot(tfd, now);
    timerfd_unlock(tfd, irq);

    if (copy_to_user(process, (void*)regs->arg2, &current, sizeof(current)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

#endif
